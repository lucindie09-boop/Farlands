# Feature status

The one table for "is it done". Detail lives where it always did: open gaps against
the old Godot game in [v1-open.md](v1-open.md), mob work in
[mob-plan.md](mob-plan.md), near-term work in [../roadmap.md](../roadmap.md), and
the per-system records in the notes files. This page is the index, not the detail.

| Feature | Status | Note |
|---|---|---|
| Chunked streaming, frustum order, shard locks | done | [streaming.md](streaming.md) |
| Greedy meshing, chunked LOD tiers, far regions | done | [ARCHITECTURE.md](../ARCHITECTURE.md) |
| Colored lighting (sky + block light) | done | [light.md](light.md) |
| Biome terrain generation, squish toggle | done | [terrain-notes.md](terrain-notes.md) |
| Fluids: poured water flows, generated water wakes locally | done | [fluids-notes.md](fluids-notes.md) |
| Block shapes, neighbour-aware shapes, collision | done | [shapes.md](shapes.md) |
| Inventory, crafting, editors, viewmodel | done | [gui-notes.md](gui-notes.md) |
| Build files from other tools (`/paste`, `.schematic`, `.litematic`) | done | [schematic-notes.md](schematic-notes.md) |
| Save format v3 (CRC, atomic write, v1/v2 load) | done | [data-schemas.md](data-schemas.md) |
| Standalone Vulkan client (no engine in the link) | done | [v1-open.md](v1-open.md) |
| SDL3 window backend (`VK_WINDOW=sdl`) | done | untested on Android — see Planned |
| Linux and macOS builds | done | CI builds both; [../README.md](../README.md) |
| Main menu, settings, chat, debug screen | done | [main-menu.md](main-menu.md), [settings-menu.md](settings-menu.md) |
| Headless probes and the seven gates | done | [probes.md](probes.md), [testing.md](testing.md) |
| Pathfinding: ground-route planner, chase routes | done | [pathfinding-notes.md](pathfinding-notes.md) |
| Mob behaviour framework (axes in `data/behaviors.json`) | done | [mob-behavior.md](mob-behavior.md) |
| Goblin and zombie bodies, sleep tiers, crowd cost work | done | [archive/mob-plan-done.md](archive/mob-plan-done.md) |
| Mixed-species crowds (profiles, not subclasses) | done | measured in [mob-behavior.md](mob-behavior.md#mixed-crowds) |
| Liquid Texture Lab page | partial | ported (run 282); its Live row answers by width only, saves `.rgba`+`.json` where the game wrote `.png`+`.json` — [v1-open.md](v1-open.md) |
| Nav trace detail (job ids, ms/expansion metrics) | partial | named residual — [v1-open.md](v1-open.md) |
| Break-chip lighting | partial | the game pins `item_light` to the break cell; the pass lights each chip where it is — [v1-open.md](v1-open.md) |
| Mob `run_away` steering | partial | steers straight; the game pathed to `flee_radius` — [v1-open.md](v1-open.md) |
| F3 CPU-time row | partial | a dash: no per-frame CPU clock on this side — [v1-open.md](v1-open.md) |
| Entry-frame spike at world entry | partial | ~21-24 ms CPU-side in the update half on the dev machine; breakdown instrument in — [../roadmap.md](../roadmap.md) |
| Mesh-rebuild tail wait | partial | ~82% mesher / ~12% band acquisition / ~4.5% tail of the convoy window; lever is a narrower band or faster build — [../roadmap.md](../roadmap.md) |
| Footfall sound | partial | the step event has no caller; positional audio not built — [../roadmap.md](../roadmap.md) |
| Mob persistence, despawn and a crowd cap | partial | cost measured; persist/despawn half open — [mob-plan.md](mob-plan.md) item 7 |
| Fight feedback (hurt/death sound, hit flash, death fall) | planned | [mob-plan.md](mob-plan.md) item 5 |
| Target cleanup on player death | planned | [mob-plan.md](mob-plan.md) item 4 |
| Headless roam probe on a real grid | planned | [mob-plan.md](mob-plan.md) item 6 |
| Reach tuning (mob vs player) | planned | [mob-plan.md](mob-plan.md) item 8 |
| Anger/flee tells, flee re-engage design | planned | [mob-plan.md](mob-plan.md) items 10-11 |
| Mob base extraction, egg spawn guards | planned | [mob-plan.md](mob-plan.md) items 13-14 |
| More mob bodies (wolf, deer, guard, bat) | planned | profiles shipped; bodies are node+model+drops+spawn — [mob-behavior.md](mob-behavior.md#what-remains-before-final-mobs) |
| `flying`/`swimming` movement policies | planned | axes exist, no consumer yet — same section |
| Mob needs (hunger, taming interaction) | planned | `fed`/`tamed` are inert flags — same section |
| LuaJIT modding API | planned | structure placement has real call sites now; the open decision is what a paste/mod sees — [../roadmap.md](../roadmap.md) |
| Phone/Android port | planned | SDL3 backend exists (`vk_window_sdl.cpp`); Android never built here — [../roadmap.md](../roadmap.md) |
| Water-on-screen capture test | planned | needs a viewpoint that puts the surface mid-frame — [../roadmap.md](../roadmap.md) |
