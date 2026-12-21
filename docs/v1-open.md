# V1's open gaps

The one list of what still differs from the Godot game. A closed item leaves this page; the
reviews it was cut from are in [archive/v1-gaps.md](archive/v1-gaps.md) and
[archive/v1-missing.md](archive/v1-missing.md), and every run behind a `closed` verdict is in
[archive/v1-runs.md](archive/v1-runs.md). `docs/migration-checklist.md` remains the feature map.

Kinds: **substitute** (the rule is ported, V1 draws or does something simpler), **unproven** (code
exists, no run or picture shows it), **structural** (the engine gave it for free), **leftover**
(the Godot extension is still in the tree).

## Substitutes a player can see

| gap | V1 today | the game | size |
|---|---|---|---|
| Screen wipe / title curtain | a falling pile of black squares on V1's own upright-column rule (`src/ui/curtain_fall.hpp`) | a block lattice dropped with 2D physics | M |
| Mob path planner | private `NavField` Dijkstra per mob on the frame thread, `kRoutesPerFrame = 2`, no smoothing, no worker, no route cache, no shared crowd field (`tools/vk/vk_mob_route.cpp`) | `path_service` A* + `path_smoother` on a worker, `nav_route_cache` mailbox, crowds share one `NavFieldService` field | L |

**Port plan (scoped 21 December):** the core is already engine-free —
`src/pathfinding/` (`NavView`, `NavField`, `NavFieldService`, `PathFinder`,
`PathSmoother`, `PathService`, `ChunkMapNavSource`) builds into the test binary
with no `godot::` names, and V1 already links `NavField`/`NavView` for
`plan_route`. `PathService::run` already returns string-pull-smoothed
`waypoints`. The work is wiring, ~300-500 lines:

1. `Mobs` gains `nav::PathService` + `nav::NavFieldService` over its `ChunkMap`,
   a `done_` map (`uint64_t` job → `PathResult`), and a `ThreadPool&` — today
   `Mobs::drive` never sees `vk_stream`'s `s.pool`; plumb it through `drive()`
   or a setter like `set_thread_pool`.
2. `Body` gains `uint64_t route_job` (0 = none). Both ask sites
   (`vk_mob_fight.cpp:168` chase, `:318` idle stroll) submit instead of calling
   `plan_route`; the body keeps its old route until the answer lands (do NOT
   clear `route`/`route_at` at ask time — an empty route mid-cook reads as
   "arrived").
3. Once per frame before bodies step: `paths_.poll()` → `done_`; a body whose
   `route_job` is in `done_` takes `result.waypoints` (NavNode support cells →
   the same `x+0.5, y+1, z+0.5` Vec3 conversion `plan_route`'s tail does), sets
   `route`/`route_at`, clears `route_job`.
4. Try `fields_.route(pool, from, goal, count, height)` FIRST on each ask —
   crowds (≥`kMinWants`=12 in a 1 s window) get the shared field for free;
   empty answer falls through to the `PathService` submit.
5. `kRoutesPerFrame`/`route_budget_left()` die with the frame-thread cost;
   `chase_search_scale` escalation maps to `submit`'s `max_expansions`.
6. Keep `plan_route` for now as the field-less fallback path or delete once
   unused; `nav_route_cache.cpp` stays Godot-side (its Dictionary glue is
   binding-only — V1's `done_` map is the equivalent).
7. Verify: `scons v1release`, `scons test`, then a crowd chase at distance —
   the 1500-goblin scenario from run 270 — plus `/nav_trace` route-drops.
| Mob draw path | triangles collected on the CPU per frame (`vk_mobs_draw.cpp`) | mobs drawn as GPU instances (`goblin_model_batch.cpp`) | S |
| Block icon art | the three faces as lit 2D quads (`vk_block_icon.hpp`) | a 3D viewport pre-renders each block, lit, into an atlas | S |
| Mob skin `.mtl` | the model's `.png` is read; the `.mtl` is not, and a part with no uv keeps one texel a triangle | the importer applies the PNG across every face | S |
| Hotbar keys | digits are bindable actions like everything else | `KEY_1`..`KEY_9` hardcoded in code | S |

## Unproven -- code exists, nobody has watched it

- **The launch loop is half walked.** Steps 1-2 of `docs/launch-loop.md` were run by the owner;
  mining, inventory, pause, a second start and the Godot side (3-8) have not been run by a
  person at the keyboard.
- **The air bar** has a picture but no `[v1] air` line; the health row prints one.
- **A goblin on screen** has no run; the model, parts and swing are code plus a test.
- **Two bodies pushing** has never printed `pushed apart`; **a body waking** has never been
  watched (the sleeping side has).
- **The tooltip** has no hover run; its box is a rule with a printed size.
- **The save cross-check, other direction**: V1 opens the game's save (run 149); the game has
  not opened V1's. A Godot build now exists on this machine, so this is runnable.
- **Phase 6's Godot-side checks**: a V1 save opened in the game, and a fresh A/B baseline.

## Structural

- **A second window backend**: `tools/vk/vk_window_sdl.cpp` is written but never built
  (`VK_WINDOW=sdl`, needs SDL3 headers/lib and `SDL3.dll` at run time); Android has not been
  built by any machine here.
- **A tree with no Godot in it** (P5): `src/godot_bindings` and `project.godot` are still in the
  tree and still build. No file in `tools/vk` includes a Godot header any more; what remains is
  the extension itself, retired only after the rows above close.

## Minor residuals (named so they are not lost)

- `Overlay::add_section_shadow` has no caller (the menu draws its own plates).
- Nav trace: no job ids or ms/expansion metrics, no provenance header; route drops counted only
  at the chase give-up.
- Break chips: the game pins `item_light` to the break cell; the pass lights each chip where it
  is.
- Mob idle `run_away` steers straight; the game paths to `flee_radius`.
- F3's VRAM row is a dash -- no counter on this side.

## Order

1. Walk the launch loop at the keyboard (the unproven rows above are the reason).
2. The visible substitutes, cheapest first: mob `.mtl`, block icons, mob draw path.
3. The path planner port -- reuse the game's `path_service`/smoother/crowd field, moving its
   Godot-coupled parts out first.
4. P5: retire the extension, last, after the rows above close.
