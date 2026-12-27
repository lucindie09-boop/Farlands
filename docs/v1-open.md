# V1's open gaps

The one list of what still differs from the Godot game. A closed item leaves this page; the
reviews it was cut from are in [archive/v1-gaps.md](archive/v1-gaps.md) and
[archive/v1-missing.md](archive/v1-missing.md), and every run behind a `closed` verdict is in
[archive/v1-runs.md](archive/v1-runs.md). [docs/archive/migration-checklist.md](archive/migration-checklist.md) remains the feature map.

Kinds: **substitute** (the rule is ported, V1 draws or does something simpler), **unproven** (code
exists, no run or picture shows it), **structural** (the engine gave it for free), **leftover**
(the Godot extension is still in the tree). The one done/partial/planned table over the whole
game is [status.md](status.md); this page stays the detailed gap list.

## Substitutes a player can see

- None left: run 275 ported the pile itself (`src/ui/curtain_bodies.hpp` -- the
  game's own gravity, contacts, still-freeze, coverage read and seal swell), the
  lattice's per-square drift and turn, and the press-to-skip blast.
- The Liquid Texture Lab page itself is ported (run 282): the game's
  full-window two-column frame, its rows, previews, dropdowns, ramp colour
  picker and footer. Its Live row still only answers by width -- V1 has no
  live push into a world layer -- and it saves `.rgba` + `.json` where the
  game wrote `.png` + `.json`.

## Unproven -- code exists, nobody has watched it

- None left: run 273 walked every row that was here (the launch loop at
  the keyboard, the air bar, a goblin on screen, bodies pushing, a body
  waking, the tooltip, the save cross-check's other direction, Phase
  6's Godot-side checks).

## Structural

- **A second window backend**: with `VK_WINDOW=sdl` set, `cmake --preset release && cmake --build --preset release` builds and runs
  `src/client/platform/vk_window_sdl.cpp` against SDL3 (run 278; `SDL3.dll` beside the exe at run
  time). Android has not been built by any machine here.
- **A tree with no Godot in it** (P5): done. `src/godot_bindings`, `project.godot` and the Godot
  shaders and scenes are gone; the client builds as a standalone executable.

## Minor residuals (named so they are not lost)

- Nav trace: no job ids or ms/expansion metrics, no provenance header; route drops counted only
  at the chase give-up.
- Break chips: the game pins `item_light` to the break cell; the pass lights each chip where it
  is.
- Mob idle `run_away` steers straight; the game paths to `flee_radius`.
- F3's CPU time row is a dash -- no per-frame CPU clock on this side. Its VRAM row is the device's used
  memory against its driver budget, not the card's total capacity.

## Order

The Godot extension is retired.
