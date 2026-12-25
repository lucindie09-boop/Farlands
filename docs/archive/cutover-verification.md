# Cut-over verification (brief 47)

Brief 47 is the last brief and the only one that cannot be closed by an agent alone: two of its
four parts need the Godot game and one needs the owner at the keyboard. This page says what each
part is, what has been run, and what is still open.

## 1. A save written by one build opens in the other

`tools/save_cross_check.py` runs the three checks that need no Godot: the digest is a function of
the files, V1's round trip on a copy, and V1's own edit surviving. The two directions that need
the game are written out in `docs/archive/save-cross-check.md`.

**State: 3 of 3.** Check a passes (two dumps of the fixture are identical). Check b passes: V1
reads the save and writes it back with the edits, the inventory and the metadata unchanged. Check c
passes (V1's pond is the only change).

The first attempt failed check b on the dump's summary line, `settings=no` before the run and
`settings=yes` after it. Reproduced five times in a fresh user folder, with check c not run first:
the edit files, the inventory and the metadata were identical, and the only new file was
`settings.cfg`. The liquid simulation writes nothing in a run with no input.

**The game does the same thing.** `SettingsMenu::_exit_tree` calls `save_settings()`
(`src/godot_bindings/settings_menu.cpp:261`), so the Godot game also writes `settings.cfg` on
quit with no change made. V1 has saved its settings on quit since `8f59c870` (brief 39);
`3d3df3b3` (brief 45) moved that file from `v1_settings.cfg` to the game's `settings.cfg`, which
is the name the dump counts, and that is the whole of the difference.

**Settled by the owner:** check b's contract is "the edits, the inventory and the world metadata
do not move". The dump's `settings=` flag is dropped from that comparison, not from the dump, so a
reader still sees whether the file is there. A settings file that both builds write on every quit
is not part of the world, and the check now says so.

## 2. The comparison with the Godot baseline

`docs/archive/godot-baseline.md` holds the game's numbers at the same pixel count. V1's side is the same page's
"The two engines, side by side" section, which holds both columns.

**State: the Godot side is re-taken, V1's side is not.** `scons timings` on 11 December gives
boot 1013.50 / 1109.50 / 1764.50 ms, a fill of 20,230 chunks in 1.833 s (11,038 chunks/s), a
settle at 4.00 s and a flight mean of 3.93 ms. They are in `docs/archive/godot-baseline.md`'s 11
December take, and they describe the release extension built on 9 December. The paired run,
`py -3 tools/check_timings.py --compare`, is what puts V1 beside them in one session, and it is
still owed.

## 3. The performance gate

`scons timings` compares boot, fill, settle and flight against the ceilings in
`timings_baseline.txt`.

**State: run, green.** `scons timings` on 11 December passes all six ceilings in
`timings_baseline.txt`, so the build is in band.

## 4. The G4 playthrough

The eight launch-loop steps, in order, with the flag or key that reaches each. `docs/launch-loop.md`
is regenerated from the checklist and lists them; this is the script to follow.

Every step is run from one command:

```text
bin/vulkan_v1_release.exe --launcher --player --edit
```

The three flags are not optional, and none of them is on by default. `--launcher` puts the title
up; `--player` makes the walking body (without it there is no body to leave, so F has nothing to
toggle and the camera is a free-flying one); `--edit` aims and edits through the game's own editor
(without it a click does nothing and no block outline is drawn).

| # | Step | How to reach it |
|---|------|-----------------|
| 1 | Start the client and see the title | the command above |
| 2 | Open the world and stand on the ground | the title's Play (the body spawns on the ground) |
| 3 | Walk, look and jump | W A S D, the mouse, Space; F toggles flight once there is a body |
| 4 | Break a block and place one | left click, right click |
| 5 | Open the inventory and move an item | E, then drag |
| 6 | Open the pause menu and change a setting | Escape, then the menu's rows |
| 7 | Quit and start again: the edits and the inventory are there | Escape, Quit, then start again |
| 8 | Open the same world in the Godot game | the game's own executable, same `user://` |

A step is complete when it does what the row says with no blocking defect open. Write the result
into `docs/launch-loop.md`'s row, not into this page.

### The session, as it stands (11 December)

The owner ran `bin/vulkan_v1_release.exe --launcher --player --edit`.

- **Step 1, the title:** seen, and the window opens over the live world.
- **Step 2, the world and the ground:** fine -- the title's Play opens the world and the body
  stands on the ground.
- **Steps 3 to 8:** still owed. Nothing has been reported for walking, mining, the inventory,
  settings, the second start or the Godot side.
- **A first attempt failed for a reason that was ours, not the build's**: without `--player`
  there is no body, so F toggled nothing and the camera stayed a free-flying one; without
  `--edit` a click did nothing and no outline was drawn. The command above is the corrected
  one, and this page now starts from it.

Two things the title picture showed were open questions for the session, because they were
judged from saved pixels only: the chat line (`v1 chat: /help lists the commands; ...`) across
the SETTINGS and QUIT rows, and the held block and the arm over the lower half of the right-hand
cards. Neither appears on the game's title, and both are fixed: `Hud::title_up()` keeps the log
and the hand off while the title is up (`docs/archive/v1-runs.md`, run 126).

## What is left

- Parts 2, 3 and 4, which need the owner's window session: the baseline re-take at the current
  commit (the page's figures are from `7aa9b510`), `scons timings`, and the eight G4 steps.
- Nothing in part 1: the checks are 3 of 3 and the owner settled check b's contract.
