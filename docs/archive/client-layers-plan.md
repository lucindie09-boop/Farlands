# Plan: split `src/client` into layered libraries

Status: done. The include graph was re-measured to zero upward edges, the
libraries are split in `CMakeLists.txt` (`farlands_client_base`,
`farlands_client_ui`, `farlands_client_render`, `farlands_client`), and
`tools/check_client_layers.py` is the `clientlayers` gate. Two judgement calls
differ from the text below: `vk_panel_blur.cpp` went to `app/` not `render/`
(it includes `vk_hud.hpp`), and `vk_menu_draw.cpp` went to `app/` with it
(its "not applied in V1" label reads the apply-hook table, which is
platform/app domain).

## Goal

`src/client` becomes a few static libraries with one-way dependencies, so UI
code cannot reach into the renderer. Enforced two ways: CMake link deps, and a
text gate in the style of `tools/check_engine_free.py` that fails when a file in
a lower layer includes a header from a higher one.

## Measured state (the reason this is not just CMake)

`src/client` is a cyclic graph, not a stack:

- `render` includes `ui` 38x (hud, overlay, launcher, menu headers) and
  `player`/`platform`/`makers`/`mobs` as well.
- `ui` includes `render` ~30x across 22 of its 96 files, plus `makers`,
  `player` (`vk_actions.hpp` x11) and `platform` (`vk_window.hpp` x10).
- `makers` includes `ui` 39x; `player` includes `render` 15x, `ui` 7x,
  `mobs` 6x, `platform` 8x; `platform` includes `render` 15x.

So the work is file relocation and type extraction first, libraries second.

## Target layers (bottom to top)

1. `farlands_core` + the engine-free dirs — unchanged.
2. `farlands_client_base` (new, optional): shared client *types* that are not
   renderer and not app logic — see step 4.
3. `farlands_client_ui` — pure widgets: hud/chat/menu logic with zero
   `client/render` includes.
4. `farlands_client_render` — Vulkan device, passes, stream, scene, plus the
   device-bound UI files moved here in step 2.
5. `farlands_client` — makers, mobs draw, player, platform, session loop.
   `v1_probes` stays its own target on top.

Allowed direction: app -> render -> ui -> base -> core. Nothing below may
include anything above it.

## Steps

1. **Move the misplaced data helpers out of `render/`.**
   - `src/core/block_table.hpp` and its .cpp are only `load_block_table()` — a JSON data load, not
     rendering. Move the function to `VoxelEngine` in core (e.g. a new
     core source reading `data/block_shapes.json` then
     `data/block_definitions.json` through `BlockRegistry`, same order, same
     stderr lines). Update ~15 callers (ui chat/hud files, makers, player,
     probes, platform main, render stream/scene_chunks). This kills 5 ui->render
     edges outright.
   - `src/client/base/vk_texture_sources.hpp` and its .cpp are CPU-side RGBA8 layer data (no Vulkan
     types). Move it next to the other client-shared code or into a new
     `src/client/base/` dir. Update 7 ui includers + render includers.

2. **Move device-bound files `ui/` -> `render/`.** These are renderer code
   misfiled as UI; keep the `vk_` names, update include paths tree-wide:
   - the overlay files (`vk_overlay`, `vk_overlay_crack`,
     `vk_overlay_path`, `vk_overlay_pipelines`, .cpp and .hpp as applicable) (take `vk_context`, `vk_allocator`,
     `vk_scene_pass`)
   - the `vk_ui_device` files (`vk_ui_device.cpp`,
     `vk_ui_device_images.cpp`, `vk_ui_device_pipeline.cpp`,
     `vk_ui_device_internal.hpp` — all under `src/client/ui/`)
   - `src/client/app/vk_panel_blur.cpp` (takes `vk_post`)
   - Audit `vk_ui`, `vk_icon_art`, `vk_item_art`, `vk_menu_apply`,
     `vk_crosshair_target`, `vk_hud_shatter`, `vk_launcher` and the `vk_chat`
     files individually (each source and header pair where both exist): move the
     ones whose render includes are real device use; for the rest, prefer
     extracting what they need (see step 4) over moving them.

3. **Re-measure.** Re-run the include matrix; the ui->render count should be 0
   before any CMake split. Remaining edges are the input/type couplings below.

4. **Extract shared types so widgets stop including `player/`/`platform/`.**
   The recurring includes are `vk_actions.hpp` (x11), `vk_look.hpp`,
   `vk_paste.hpp`, `vk_viewmodel.hpp` (player), and `vk_window.hpp` (x10),
   `vk_options.hpp`, `vk_keys.hpp`, `vk_apply` headers (platform). Most are PODs
   or option structs. Either:
   - move the pure-type headers into `src/client/base/` (new dir, its own lib
     or folded into ui), or
   - accept that input-owning widgets (chat input, menu navigation) are app
     code and leave them in the top lib — decide per file, do not force it.

5. **CMake split.** In `CMakeLists.txt`, replace the single
   `farlands_client` source glob with per-layer lists:
   `farlands_client_ui` (src/client/ui minus moved files),
   `farlands_client_render` (src/client/render + moved ui files),
   `farlands_client` (makers, mobs, player, platform, ui leftovers that are
   app-coupled). Link: render PUBLIC ui, client PUBLIC render+ui. Watch the
   existing "world extras" glob/dedup block — it keys off
   `FARLANDS_CORE_SOURCES`, keep that working.

6. **Gate.** Add a new check_client_layers.py under tools/ in the style of
   `tools/check_engine_free.py`: for every source and header under `src/client/ui`, fail on
   `#include "src/client/render/` (and any higher layer per the final map);
   for `src/client/render`, fail on includes of `makers|mobs|player|platform|
   probes`. Wire it into the `gates` target beside the other checks. Run
   `python tools/check_docs.py --fix` if file counts in docs move.

## Traps

- Includes are full paths from `src/` (`#include "src/client/app/vk_hud.hpp"`),
  so moving a file means updating every includer — do it with a scripted pass
  and let the build find the stragglers.
- `vk_scene_session_loop.hpp` and friends include many ui headers; the top lib
  is allowed to see everything, so only lower layers need clean include lists.
- Static libs do not enforce include direction at link time — the gate in
  step 6 is the enforcement; do not skip it.
- Keep every moved file under the 500-line cap and run
  `cmake --build --preset debug --target gates` before committing, plus
  `bin/run_tests.exe`.
- `cmake.cmd --workflow --preset debug` is the build; `python` is not on PATH,
  use `python3` or the AppData path.
