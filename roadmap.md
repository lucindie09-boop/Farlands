**Not in any particular order, important things that will be done soon**

Ten worked-out UI ideas live in [possibility.md](possibility.md) - small, precise,
felt-every-second things. They are ideas, not tasks; move one in here when it gets picked up.
Open gaps against the old Godot game live in [docs/v1-open.md](docs/v1-open.md), the
remaining mob work lives in [docs/mob-plan.md](docs/mob-plan.md), and the one
feature status table (done / partial / planned) is [docs/status.md](docs/status.md).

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
  band. The mesher-versus-tail split timer is in (`MeshWorkerBand`/`MeshWorkerTail`,
  printed as the `worker task=… band=… mesh=… tail=…` suffix on `stream 1s` lines): the
  hold is ~82% mesher, ~12% band acquisition, ~4.5% tail, so an earlier band release
  buys ~5% of the convoy window — the lever is a narrower band or a faster build.
  Numbers and reasoning: [docs/rendering-notes.md](docs/rendering-notes.md).

- The one-time frame at world entry: about 105 ms when the world becomes visible, flat in the
  load, about half of it the renderer. The breakdown instrument is in (`[v1] entry-frame:`,
  worst of the streamed run's first 1200 iterations, wall split into update-half / cpu-work /
  flush upload+record / gpu and per-pass timestamps); on the dev machine the worst entry
  iteration measured ~21-24 ms wall with the GPU under 0.3 ms of it — the spike here is
  CPU-side in the update half, not the renderer the original note guessed.

- Footfall sound: nothing in the client steps on a tick boundary yet, so the step sound event
  has no caller. Positional audio is also not built.

- Phone port: the window has an SDL3 backend behind `vk_window_sdl.cpp` (run 278), but Android
  has not been built on any machine here.
