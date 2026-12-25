**Not in any particular order, important things that will be done soon**

Ten worked-out UI ideas live in [possibility.md](possibility.md) - small, precise,
felt-every-second things. They are ideas, not tasks; move one in here when it gets picked up.
Open gaps against the old Godot game live in [docs/v1-open.md](docs/v1-open.md), and the
remaining mob work lives in [docs/mob-plan.md](docs/mob-plan.md).

## Open work

- LuaJIT modding API (custom models, block models, pathfinding access, explode, break/place,
  structure placement, on\_break hooks) - the structure/schematic system this used to block on
  now exists (`src/schematic/`: both build-file families, `data/minecraft_blocks.json`,
  `paste_plan` and `BlockEditor::apply_paste`, driven in game by `/paste`), so structure
  placement has real call sites to bind to rather than being new work; what is still missing is
  a decision on whether a paste is moddable at all, and on what an `on\_break` hook sees now
  that drops, `crush_result` and family collapse are separate steps.

- Water on screen: take a capture from a viewpoint that puts the water surface in the middle
  of the frame, so a test can tell it apart from the sky by colour.

- The mesh-rebuild tail: a clean rebuild still waits about 23 ms behind a worker's shared
  band. Add a mesher-versus-tail split timer before editing the lock.

- The one-time frame at world entry: about 105 ms when the world becomes visible, flat in the
  load, about half of it the renderer.

- Footfall sound: nothing in the client steps on a tick boundary yet, so the step sound event
  has no caller. Positional audio is also not built.

- Phone port: the window has an SDL3 backend behind `vk_window_sdl.cpp` (run 278), but Android
  has not been built on any machine here.
