# Mob plan

What is left to do on the goblins, in the order it is worth doing, written at the end of the
session that gave them a real fight: a chase that plans, a pack that answers a punch, a leash, a
close-in attack, and an egg that spawns one. Each item says what a player sees today, why it is
worth the change, and — where it is cheap to say — what it touches.

The order is by value, not by size. The first two are things a player would call broken; the
next
few need a decision about the game rather than more code; the last group is the structure that
keeps the second mob from costing a week.

Six of these are already done and are kept here so the reasoning survives: **1** (a chase
that cannot reach its target gives up), **2** (which cell a chase is aiming at, including the
low-roof bug in the column scan), **3** (mob bodies collide with each other and with the
player), **9** (water and fall damage), which landed with the same walk, **12** (mob
attributes as data), and **16** (looting, which arrived after this list was written).

## The body is native now

The old GDScript body (3,556 lines, the largest per-frame script) is ported to
`src/godot_bindings/goblin.cpp` and its siblings: `Goblin` is a `Node3D` with the same `class_name`, the same exported
properties and defaults, the same signals and every method the scenes and probes call, split by
subject -- `goblin_think` (the 20 Hz tick and the chase), `goblin_plan` (routes, flows, the chase
budget), `goblin_ground` (world predicates and the swim), `goblin_move` (`_steer`, hops, the walk),
`goblin_loot`, `goblin_body` (damage, drops, the swing), `goblin_frame` (the frame's sim step and
tick drain), `goblin_sleep` (the parked crowd), `goblin_properties` (the script's fields as
properties) and `goblin.cpp` (lifecycle, attributes, the trace). The script's private fields stay
reachable by name (`body.set("_wet_target", true)`) through generated accessors in
`goblin_state_fields.hpp`, because several probes drive the body that way. The scripted stand-in sim
five probes hand the body is accepted too (`goblin_sim_view.hpp`): the field is a `Ref<RefCounted>`
that calls the engine's `MobBody` directly when it is one and duck-calls otherwise.

The route table moved with it (`NavRouteCache`, a static `poll`/`take` pair over
function-local statics). The GDScript script it came from and the `NavRoutes` delegate that
succeeded it are both gone: the class is bound itself, and the bodies call it directly.

**Measured on one body in one world and one state, 4,000 calls a round, best of five rounds, the
GDScript and C++ arms interleaved twice before the script was deleted. `probes/probe_goblin_tick_cost.gd`
runs the same measurement on the native body alone and prints the script's pair beside it, so the
before/after can be re-checked with one command:**

| call | the script | `Goblin` | |
|---|---|---|---|
| `_steer` | 0.362 / 0.358 us | 0.110 / 0.115 us | 3.2x |
| `_advance_ticks` | 3.526 / 3.616 us | 0.859 / 0.993 us | 3.8x |

Step 4 of this port had nothing to optimize beyond that: the profile put the 20 Hz decision layer
at ~4.5 us of the ~10 us a body cost a physics frame (`probes/probe_goblin_swarm.gd` columns), and
the port replaced that layer wholesale -- the numbers below are the language change plus the direct
calls, not a changed algorithm. `probes/probe_goblin_tick_cost.gd` reads the native pair at
1.03-1.22 us against the script's 3.53-3.62 (the table's 0.86-0.99 was taken in the same process as
the script arm, which is the tighter comparison), so it lands at about a third. No other layer was
touched: the frame step, the loop and the collision work are the script's, in the script's order.

## What the review checked

The port was reviewed against the script before it was measured, and the checks that found
something are the ones worth naming:

- **The method surface.** All 129 functions of the script are present, folded into an inline
  helper, or bound under the script's name; the names other `.gd` files and probes actually call
  were listed from the tree (`call("_...")` across `probes/` and `scripts/`) and every one of them
  answers: `_steer`, `_advance_ticks`, `_update_enemy`, `_update_gaze`, `_take_route`,
  `_abandon_route`, `_give_up`, `_lip_clock`, `_rise_clock`, `_swim`, `_swim_along`, `_walk`,
  `_stand_over`, `_standing_cell`, `_route_level_ok`, `_steps_down`, `_hop_ahead`,
  `_set_look`, `_pick_walk_look`, `_take_hurt`, `_held_items`, `_sleep_awake_distance`,
  `_set_asleep`. The last two were the only ones missed, found by this check and bound as the
  script's names beside the port's spellings.
- **Signals.** The script declares none (only `Node3D`'s own), so there is no emission site to
  compare; `probe_bindings` lists the seven inherited ones.
- **Private fields.** All 105 script `var _...` names are still reachable by `get`/`set`: 59 as
  `ADD_PROPERTY` rows (`GOBLIN_BIND_PROP`/`GOBLIN_BIND_PUBLIC`) and 52 through generated accessors
  (`GOBLIN_BIND_STATE`, `goblin_state_fields.hpp`), because probes drive the body by field
  (`_wet_target`, and `_lip_frames`' absence).
- **Tick versus frame.** `_advance_ticks` is called with elapsed ticks and clamps like the
  script; `_frame_body` keeps the script's order (sim step, position write, tick drain, steer,
  render). The probe state lines show the same tick counts on the same world.
- **By-reference aliasing.** GDScript passes `Vector3` by value; a `const Vector3&` parameter that
  outlives a mutation of its source is the one place that can differ. `loot_forget` took
  `loot_target_` by reference and then cleared that member, so a pile it could not reach was
  remembered at infinity and re-chosen forever; it takes the point by value now. `probe_goblin_loot_run`
  found it and passes.
- **Rounding and widths.** `floori`/`roundi`/`int(...)` sites became `goblin::floori`/`std::floor`
  of a double; state is `double` as GDScript float is, and only the `MobBody`/`Vector3` boundary
  narrows to `real_t` (float), which is the script's own boundary. `Vector3.INF` is real infinity
  in both (the script's `INF` is `(inf, inf, inf)`), and the two scalar sentinels that started as
  `1e30` (`_closest`, `_rise_gap`) are `kInf`, which is now `std::numeric_limits<double>::infinity()`
  -- the same value the script held, so a probe that reads one back and compares it to `INF` gets
  the same answer it always did.
- **Every early return.** `_update_enemy`'s order (dead target, anger/leash give-up, flee, reach
  with slack, closing) and `_lip_clock` were compared line for line and match; the probe suite
  pins the rest.

## Parity, probe by probe

`probe_goblin_fight`, `probe_goblin_roam` (walked 5.68 blocks over 226 frames, biggest step
0.087), `probe_goblin_flee`, `probe_goblin_loot` (all ten kills, their drops and torch counts),
`probe_goblin_loot_run`, `probe_rise_giveup`, `probe_mob_attributes`, `probe_mob_push` and
`probe_bindings` (60 methods) pass. Five probes are stale on this world rather than ported wrong,
and each was run against the GDScript body in a throwaway copy to prove it:

- `probe_goblin_roam` still asks for a stroll its silenced idle never takes, and for a punch to
  drop a route the world no longer gives; both fail on the script too, while its walk passes.
- `probe_swim_route` still reads `_lip_frames` (the field is `_lip_ticks`, so `int(null)` aborts
  it) and expects a lip to survive 89 frames against a 30-tick give-up. The script fails it too.
- `probe_goblin_corner` never quits on either body.
- `probe_goblin_water` fails "never left the pond" and the pond chase on the script body as well
  (it fails a staircase the port passes).
- `probe_goblin_swarm.gd -- --wake` and `-- --support` park nothing in this headless world for
  either body, so they time no wake; the six scenarios, `--tiers` and `--session` run. That the
  script parks nothing there too was checked during this work against a copy restored from git, so
  it is a finding of that session rather than something the tree can re-run now.

`probe_goblin.gd` asks what the spawn tool makes, so it runs with `FARLANDS_BATCH_FRAME=0`: a
batched goblin frees its tree and part meshes by design, and the control arm keeps the ordinary
rig the probe inspects. It passes that way; the batch's own frame, draw and session paths are
`probe_goblin_drawcalls.gd`'s and `probe_goblin_swarm.gd -- --session`'s subjects, and the draw
probe is windowed and not expected to pass headless.

## What a player would call broken

### 1. A chase that cannot reach its target gives up — done
The search returns a best-effort route to the frontier it reached when its budget runs out, so a
player on a pillar, behind a sealed wall or in a pit it cannot climb still leaves the goblin
with
something to walk to, and it stood under that target for the whole of its anger window.
`CHASE_WAIT_TICKS` in `src/godot_bindings/goblin_config.hpp` is the rule now: three seconds with nothing to walk
and
nothing being planned ends the chase. A long way round keeps a route under its feet the whole
time, so it is never cut short by this — the patience measures having nowhere to go, not being
far
away.

### 2. Which cell a chase is aiming at — done
The goal was already the player's own feet cell, anchored by the planner. The bug was in that
anchoring: `NavView::column` answers "what surface could an agent arrive on from a neighbour",
which may be up to `max_rise` *above* the hint, and the endpoints were anchored with it. A
collision in either of the two cells over a body's head — the roof of a two-block gap — was read
as that column's floor, so a body under a low roof planned from standing *on* the roof, and a
goal
under one resolved on top of the ceiling over the player. `NavView::column_at_feet` is the other
question and the planner's endpoints use it: the surface must be at or below the feet the caller
stands at. Moves are still generated from `column`, where a surface above the hint is exactly
what
a step up onto the neighbour is.

The remaining form of the same report — a player standing at the edge of an overhang, where the
column under their feet legitimately holds no platform — is not fixable this way: the planner's
world model holds **one surface per column** and does not represent walking underneath an
overhang at all (`tests/test_nav_view.cpp` pins that). That one landed as the sequel: the goal
is
aimed at the cell the player stands in, the planner anchors it on the neighbouring column whose
surface puts a body's feet in *exactly* that cell (`Pathfinder::resolve_goal`), and a chase
walks
up the staircase ten blocks round instead of standing on the plain three blocks under its target
— which the search used to call `found`, because it is a cell a body can stand on. A chase's
patience counts a plan in flight as nowhere to walk too, so a re-ask every few ticks can no
longer
keep the three-second clock reset, which is how it stood there indefinitely.

A third one came out of the same trace, in the search rather than the chase: **expansions** were
resolving a node's column with the "what could arrive here" question, so a ceiling two cells over
the body's head was read as its floor. Routes then carried moves no body can make — a three-block
rise in one step — and the walk answered by pressing at walls and hopping at one-block gaps it
cannot fit through. The search expands with `column_at_feet` now, and only the TARGET of a move
still looks above the hint, which is what a step up is.

A fourth came out of walking what those routes said. The planner **hops** a one-cell gap, and
the walker only knew how to press jump at a block it was blocked by — a gap blocks nothing — so
the hop read as a clear edge: the body walked off the lip, fell in and asked for the same route
again. The walk jumps off the lip now (`goblin_move.cpp`), in the window the arc was measured in (0.9
blocks airborne at a mob's pace against the 0.7 a gap needs), and the planner no longer emits
the hop that cannot be taken at all — one that climbs, where the rise spends that clearance.

### 3. Mob bodies do not collide with anything — done
A goblin walked through the player and through other goblins, and `CHASE_STOP` (0.9 blocks, about
two bodies' half-widths) was a number standing in for a body that did not exist: a pack of five
read as one silhouette. Bodies are boxes now, and two boxes in one place is not something the
reference allows either — its answer is `Entity::push(Entity)`, which
`src/engine/entity_push.cpp` implements as written because the FEEL is the point:

  * the two boxes have to intersect, which is the test the reference gets from the query that
    finds an entity's neighbours;
  * the pair is decided on the larger of the two centre gaps, horizontally, and the push is
    normalised by that gap's SQUARE ROOT rather than its length, with the factor capped at one —
    so a wider pair is pushed the full `kEntityPush` (0.05 a tick, a block a second) and a pair
    that barely overlaps is nudged less, which is what stops a crowd in a doorway exploding;
  * two bodies sharing a centre exactly are left alone: there is no direction to pick, and the
    reference has the same hole. The next tick's walk separates them.

The push is VELOCITY, not a position write: `PlayerSim::push` is `velocity_ += velocity`, so the
world's own collision still resolves it against the ground and nobody is ever pushed through a
wall or off a ledge by it. It is once a TICK rather than once a frame (a frame-rate call would
make a fast machine squeeze twice as hard), it is applied to both bodies at once, and a pair is
answered by whichever body has the lower instance id so it costs one push rather than two.

The player is a body in the same list: `goblin.cpp` pushes his half through a `push` binding on
`PlayerController`, so a pack leans on the body it is crowding the same way the bodies crowd each
other. Being leaned on is not a blow — it opens no hurt window and cancels no route; `CHASE_STOP`
is still where a chase plants itself, but it is now a walking choice rather than the only thing
keeping a goblin out of the player's box.

`probes/probe_mob_push.gd` puts three goblins inside one body's width of each other, and one
inside the player, and checks they come apart to a body width; `tests/test_entity_push.cpp` pins
the arithmetic, the box gate, the cap and the coincident-centre hole.

### 4. Target lifecycle around death
When the player dies the goblins keep swinging at the body, and their anger survives the
respawn,
so a return can be met by a mob that is already angry across the map. `died` should clear every
goblin's target. Cheap, visible, and the one path a stub-world probe cannot see.

### 5. The fight has no sound and no reaction
No hurt sound, no attack sound, no death sound; no red flush on a hit, no death animation, no
loot. A blow is currently a number going down. This is the highest feel-per-line item left: hurt
flash and death fall are local changes to the goblin's model and health, sound needs only the
existing audio path checked.

## Needs a decision, not just code

### 6. A headless roam probe that can run
Every behaviour is proved against a stub world; the one thing never tested is a goblin pathing a
real chase, which is where all four of the last reports came from. A synthetic grid with a
platform, a ledge, a pit and a valley would pin the platform, leash and close-in cases as
regressions. `probes/probe_path.gd` is red on its own precondition at spawn today, so the nav
suite is dead weight until that is fixed too.

### 7. Persistence, despawn and a cap — now measured
If a spawned goblin is only a scene node, a save/load wipes it and the egg is a toy. A
spam-clicked egg is also an unbounded per-tick cost — each chaser raycasts for sight every tick
and plans every few. Persist a spawned mob (position, health, no target) and despawn it past
about
128 blocks, as the game does.

**What a crowd costs, measured** (`probes/probe_goblin_swarm.gd`: five counts × five scenarios ×
20 s windows, `render` with `_physics_process` switched off). At n=100, against the same run's
n=0 row:

- `render` 11.8 ms against 7.7 — about 41 µs a body a frame for the model, the batch writes and
  the light, with NO behaviour running at all. **The `AnimationTree` is the biggest single piece of
  it** — but the first attempt to show that failed, and how it failed is worth keeping: forcing
  `_tree.active = false` on every body did not move the crowd's delta, because `_animate_body`
  re-activates an inactive tree on its next frame, so the "arm" was a no-op. Detaching the tree
  (`_tree = null`, which `_animate_body` answers by returning) is the arm that works, and it prices
  the tree's own evaluation at **13.5 µs a body**. The batch write is a separate matter and is
  priced on its own now (`probes/probe_crowd_draw_cost.gd`).
- `sim` adds ~2 ms (the tick layer, the collision probes, the crowd's push); the chases ~1.3 ms
  more on a moving target. At n=189 `sim` is +1.6 ms and `paths` +4.8 ms of process time.
- `draws` does not track the crowd (270 with no goblins, 325 at 100, 329 at 189, and 251 in
  another run of the same scene), so the six-draw claim holds: `probe_goblin_drawcalls.gd` still
  reads 6 at 1, 10, 32 and 100.
- The planner shows as `path_ms`/`cores`, not as frame time at rest: 38 s of planner work over a
  20 s window at n=100 (1.9 cores), 37 s at n=189.

**Landed from that** (no behaviour change): a body's six batch writes became one call
(`BodyBatch::write_parts`, the part order resolved once at register) instead of six named
lookups — and that one call has since moved out of the bodies altogether (the last paragraph
here); a hand's id is read as the body's own field instead of `has_method` + `call` per hand
per frame; `MobLights` (native) keeps the group list and rebuilds it on `node_added`/
`node_removed` instead of walking the group, allocating a Dictionary per light and sorting every
frame; and a standing body no longer rewrites the tree's two parameters every frame. The
instance uniform on a batched body's hidden nodes **stays**: `probe_goblin_drawcalls.gd` reads a
body's light from it, so removing it removes the only window onto the crowd's lighting.

**The first goblin also cost the frame on its own.** `scripts/nav_trace.gd` is installed by the
first body to wake and then lives for the session, and its player track asked for a 3×3 column
map — 135 block reads through a Variant `call` — **every frame**, before the cheap gates, so a
player standing still paid for it. `probes/probe_nav_trace_cost.gd` prices it at **0.19 ms a
frame** (5% of a 4 ms frame, a fifth of an 800 fps one), measured by toggling `set_process` on the
same recorder A/B/A/B. The map is now read at most four times a second, and only when the player
is still; the same probe reads **0.012 ms**. In a session whose baseline is 800 fps that is most
of the step between "no goblins" and "ten goblins".

**A walking crowd is dearer, and the probe was not measuring one.** `sim` and both chases pin
`_idle_ticks`, which is what makes them a clean read of the tick layer — and what made every body
in them stand still. The probe now has a **`wander`** scenario (nothing pinned: strolls, glances,
its own plans) and that is the row a player's "100 goblins" is measured against: **7.18 ms per 100
bodies = 72 µs each**, which is the ~75 µs per body a live session shows at ten. Two cuts landed
against it take that to **6.10 ms (61 µs)**: a batched body re-reads its cell light on a cell
crossing or every 0.25 s rather than every frame (`get_light_at` takes the chunk map's locks), and
re-feeds its hand materials ten times a second rather than every frame (fifteen
`set_shader_parameter` calls, per body, for the quarter of a crowd carrying a torch). Neither is
close to enough — 100 bodies at 61 µs is 6.1 ms, and a 500 fps frame is 2.0 ms, so the crowd has
to cost ~8 µs a body. That is the next two stages and not more GDScript: one native call writing
the crowd's MultiMesh buffers, and pose composition off the per-body `_process` entirely.

**The crowd's buffers are one call now, and it was worth 79% of that path — not of the frame.**
A `MultiMesh` buffer is per PART, so the crowd is six uploads however many bodies there are, and
the per-body writes were ~1,200 GDScript-to-native dispatches a frame for what arrives as six.
`Bodies.draw_crowd` (`src/godot_bindings/bodies.cpp`) reads each live body's part transforms and
its eased `_body_light` and writes every part's buffer once. `probes/probe_crowd_draw_cost.gd`
holds the two ways against the same hundred bodies inside one frame — no streaming, no settle, no
frame clock in the difference, best of twelve samples: **425 µs a frame (4.25 µs a body) against
91 µs (0.91 µs a body)**, so the path is **79% cheaper and 334 µs of a 13.4 ms frame is gone**.
The whole-frame table agrees to the size of its own noise (6.10 → 5.91 ms, 59 µs a body), which
is the honest reading: the draw path was under 6% of what a crowd costs, and the remaining ~55 µs
a body is the pose and behaviour scripts. Only stage 3 changes that.

The instance float order is not taken from the docs — `render/multimesh_instance_layout.hpp`
records that getting it wrong is silent — so `draw_crowd` LEARNS it on its first frame by packing
a non-symmetric transform through the engine's own setter and reading back which of the two
orders it wrote; with no renderer to ask it falls back to the setters, which are always right.
`probe_goblin_drawcalls.gd` caught a real bug on the way: the body mapped its parts onto the
batch's order with `find_child`, which does not see an arm (not a direct child), so the slot held
`[leg, leg2, head]` and the head's transform was drawn where the torso's belongs — 0.56 blocks
high. The named fallback had hidden it for months, because that path looked parts up by name. The
slot is now mapped from the body's own drawn part nodes.

**A body's frame, split.** `probes/probe_body_frame_cost.gd` arms the same hundred bodies three
ways (``skip_head_look``, `_tree = null`, `set_process(false)`) and alternates them:
**31.5 µs a body**, of which the **`AnimationTree`'s own evaluation is 13.5**, the **GDScript
driving it 2.5**, and **the rest of the chain 15.5** (the eased light, the two hands' materials and
seats, the hand stand-ins, the batch feed). Two cuts came out of that split and are in: the look
controller a body's head mirrors was resolved by an ancestor walk plus a `get_node_or_null("Player")`
on the scene, twice a frame (`_track_head_look`, and `_aim_pitch` inside it), and a goblin's answer
is permanently "none" — it is cached now; and the eased light lands on its target within half a
byte (`LIGHT_SNAP`) so the six instance uniforms it feeds are written when the value MOVES, not
every frame forever (an exponential approach never arrives). Together: 36.4 → **31.5 µs a body**.

**What that means for pose composition in C++.** The tree is 13.5 µs of it, and no amount of
GDScript shaving reaches it — a native pass that samples baked clips and writes the six part
transforms is the only thing that does. It is not a drop-in replacement either: the body's pose is
`Blend2(rest, run)` with `Add2(idle)` over it, and the idle is a 4.2 s loop while the run is a
0.47 s cycle, so the pose is a function of the walk weight AND two independent clocks. Baking it
means either a table over both clocks or moving the additive layer into each end of the blend, and
both are second-order different from what `probes/probe_goblin_anim.gd` and
`probes/probe_player_anim.gd` measure today. That is the work, and those two probes plus
`probe_goblin_drawcalls.gd` are its acceptance.

**Stage 3, the native pose pass, is in.** A batched body no longer steps an `AnimationTree`: its rig's
three clips are sampled once into tables (`pose_tables`, baked by the native `PlayerModel` at the batch's
own part order) and `Bodies.pose_crowd` composes each part as `slerp(rest, run, swing) * idle_delta`
and writes the NODE's quaternion -- so everything that reads a body's bones (the anim probes, the
hand stand-ins, the grip maths) still reads what the clips would have made. The body's own
`_process` keeps only the walk amount and the two clock integrations (`_run_time` at the walk's
rate, `_idle_time` at one second a second), which is the work the tree used to do internally.

The arithmetic was not guessed. `probes/probe_pose_semantics.gd` drives a real body's tree with
the blend at 0 and compares its output against three candidate readings of
`AnimationNodeAdd2` (absolute multiply, delta multiply, component sum) over the idle's whole
cycle. All three tie, because on this rig the **rest pose is the IDENTITY** -- the mesh carries
the pose, not the node rotations -- and the idle clip is itself a delta of a degree or two. That
is the case where the readings cannot disagree, which is worth knowing before a rig whose rest is
not identity arrives: the bake stores the idle as `rest^-1 * key` for exactly that reason.

What it is worth, measured: a body's own frame went from **31.5 µs to 25.5 µs** (`full −
no_process`, best of the two rounds in one run), and the crowd's drawing gate is unchanged
(`probe_goblin_drawcalls` still passes, six draws at any count). A second run of the same probe
read 39.5 µs for the same code, which is this machine's ±30% -- the honest claim is the shape,
not the digit: the 13.5 µs tree is gone from the frame and what replaced it is the script that
drives the clocks. The obvious next cut is `_walk_speed`, whose ancestor walk now is the biggest
thing left in that script (it is cached as of this pass, and the number above already includes
that). The `no_clips` and `tree detached` arms of `probe_body_frame_cost` no longer measure what
they were built for once bodies are posed natively -- `tree = null` changes nothing then -- so a
future reader should take `full − no_process` and nothing else from it.

Three traps this cost, all silent: the tables are stored under `rig|<part order>` and a *cached*
bake handed the batch the bare rig key, so the pass returned -1 and the crowd froze (found by
`probes/probe_pose_pass.gd` on a REUSED slot -- the first body posed fine); `Animation` has
`track_get_type`, not `get_track_type`, and the wrong name failed per call rather than at load,
leaving every part marked unanimated; and a pass that writes every part straightens the HEAD,
which no clip turns and `_track_head_look` owns -- the tables now carry an `animated` mask and the
head is skipped.

**Stage 3b, the whole body's frame, is in too.** The clocks, the walk-speed read and the eased cell
light were still GDScript, and they were the next thing `probe_body_frame_cost` pointed at. They are
`Bodies.crowd_frame` now: per body it reads the velocity off the node that answers `get_velocity`
(resolved once at register and handed over, so the pass never walks the scene), eases the walk
amount, integrates the two clocks per slot, reads the cell light on a crossing or every quarter
second, eases and snaps it, writes the six part nodes' `item_light`, writes `_body_light` back for
the hand materials, and poses the five animated parts. The body's `_process` returns before all of
it (`_native_frame`). Hand SEATS did not need moving: `_sync_offhand`/`_sync_main_hand` return on the
first line unless the hand's id CHANGED, so a seat costs nothing per frame and only the two id
reads stayed in the script.

Measured the same way, on the same probe: **25.5 -> 23.4 us a body** (2.338 ms for a hundred). That
is a smaller number than the work sounds like, and the probe says why -- what it now attributes to
the body is 10.5 us of head look and 12.9 us of hands, light feeds and stand-ins. The clocks and the
light were never the biggest item; they were the easiest to misattribute, because they lived inside
the same `_process` as everything else. Near a few microseconds needs the head look and the hand
feeds native as well, which is a different job (the aim maths, not arithmetic on state the pass
already holds).

Two traps, both of which the drawcalls gate caught rather than any timing number:

- A body hands its rig to the batch during ITS `_ready`, and the batch's own `_ready` (which sets
  `_native`) may not have run yet, so `set_pose_rig` read `_native` as false and quietly took the
  SCRIPT path -- the pose still worked (that is the other call), and only the light gave it away:
  "0 of 6 parts handed item_light". Ask `ClassDB`, not the batch's own flag.
- The uniform has to be stored as the type the script side reads it as. C++ wrote `Color` where
  `player_model` writes `Vector4`; the shader cannot tell, but `probe_goblin_drawcalls` reads the
  uniform EXPECTING a Vector4 and died on the type, halfway through its own run.

`bodies.cpp` went past the 500-line cap with this, so the pose and frame machinery moved to
`src/godot_bindings/body_pose.cpp` (same convention as `chunk_manager_*`): `draw_crowd`, which owns
the MultiMesh buffers, stayed in `bodies.cpp`.

**Stage 3c: a batched body runs no `_process` at all.** The frame pass took the rest (the neck, the
stand-ins, the hand items' light, the two hand-id reads, the 10 Hz material feeds) and
`_install_batch` calls `set_process(false)` on the body. What C++ cannot know -- a hand CHANGING, an
inspection raising an arm, a swing -- is still the script's: the body sets `_scripted_frame` and the
pass calls its `_process(delta)` back for as long as that lasts. The two hand-id reads stayed
native (two property reads and a comparison) so a hand fills in the same frame it changes, and the
feeds are the pass's own 10 Hz clock calling `_feed_hands`.

Measured: **23.4 -> 19.4 us a body** (1.944 ms for a hundred, `probe_body_frame_cost`; its frame
pass arm read 19.6 us). At a hundred goblins `probe_goblin_swarm` reads **145-179 fps** (163 in the
wander arm) against **257-264** with no crowd, so the crowd is 2.3 ms of frame -- and that delta
includes the goblins' own AI and path planning, not only the body.

That is a 4 us win, not the 15 the arm decomposition suggested, and the reason is worth recording:
what was left was ~10 ENGINE calls a body a frame -- five part quaternions, the head's own, two
stand-in transform copies, a hand item's uniform, a global transform read for the cell, the
velocity call -- and C++ removes the DISPATCH around a call, not the call.

**Stage 3d: the stand-ins are gone and it bought nothing, measured.** The next suspect was the
structural one: a hand item used to hang from a `Node3D` under the body that copied its arm's
global transform every frame (and hid the arm, because a hidden arm hides its children). It now
hangs under the ARM, and the arm stays `visible` with `layers = 0` -- `layers` is not inherited, so
the part draws nothing while the torch under it draws. That deletes the stand-in nodes, the pair
list, the copy and its plumbing, and `probe_goblin` holds the torch where it belongs.

What it did NOT do is make the frame cheaper: three runs of `probe_body_frame_cost` on this build
read **16.0, 24.8 and 40.1 us a body** against **19.4** for the build with the copies, and the
swarm reads 158 fps in the wander arm (169 render) against 163 (179) before -- overlapping, and the
run-to-run spread is several times any difference between the two. The reason is worth keeping: a
child of an animated arm does the SAME transform composition the copy did, one level down inside
the engine, so the work moved rather than went. Nothing about the engine call budget changed, and
that is what a body's frame is: ~10 calls of 1-2 us each. The change stays because the code is
smaller (no stand-ins, no pair list, no sync), not because it is faster -- and the recorded lesson
is that a 'structural' idea still has to be measured before it is described as a win.

One trap, and it is the same shape as the last one: `_native_posed` -- the flag the pass reads to
know the frame is its own to write -- was set by the `_process` that is now off, so every body was
skipped after the first frame and `probe_goblin_drawcalls` said so plainly (a leg that never turned,
a light stuck at zero). It is set once, at install, beside `set_process(false)`.

`body_pose.cpp` split again for the cap: the frame pass is `body_pose_frame.cpp` and what the two
share is `body_pose_internal.hpp`.

**Stage 3e: the pose RATE is the lever, and it is not enough.** The pass now takes a `pose_seconds`
interval: 0 (default) writes the part quaternions every frame as before, a longer value holds the
limbs at their last written pose between writes while the light, the neck and the hands keep their
own cadences. Measured at 30 Hz (`probe_body_frame_cost`'s coarse arm, and `FARLANDS_POSE_SECONDS`
for the swarm):

| | a body's frame |
|---|---|
| pose every frame | 20.9 us |
| pose at 30 Hz | ~10.1 us |

so the five part writes are **10.8 us a body** -- half the frame, and the single biggest item anyone
has found in it. That is the best lever on this list, and in the whole-scene swarm it is worth about
7%: 170 fps in the wander arm at a hundred goblins (165 render, 139-170 across the six) against
158-169 before, with the same scene at 260-288 with no crowd.

**And the 500 fps question, with the right floor under it.** The first version of this paragraph
answered it from `probe_goblin_swarm`'s own scene -- 3.6-3.9 ms empty, 260-288 fps -- and concluded
that no crowd lever could reach 500 because the floor alone was over 2 ms. That floor is the PROBE's,
not the game's: the player's own empty frame is **900 fps (1.11 ms)** outside chunk generation. The
arithmetic that matters is:

  500 fps = 2.00 ms  ->  0.89 ms for a hundred goblins  ->  **8.9 us a goblin, all in** -- body,
  AI, pathing and the lot.

At 30 Hz posing the body alone is 10.1 us, which is already the whole budget; every-frame it is
20.9. So this lever does not reach 500 by itself either, but it is the first one that makes the
target arithmetically reachable at all: it more than halves the body, leaving the neck, the light,
the hand reads and the velocity call as the next ~10, and the goblins' own behaviour (the probe
shows ~28 us a goblin total against a 10 us body, so ~18 us is sim and AI) as the rest. The probe's
absolute frame numbers should not be read as the game's -- its test scene is heavy -- only its
deltas should.

The interval is **30 Hz as of this change** (`goblin_model.POSE_SECONDS`), on the player's own
request to try it on the real game: half a body's frame is worth a stepped walk that reads in a
close-up and not at crowd distance. `FARLANDS_POSE_SECONDS` sets another rate without a rebuild and
`FARLANDS_POSE_SECONDS=0` puts the every-frame writes back, which is the A/B to run against the
same mob count. The probe pins its own rate (0 for its every-frame arms, 1/30 for the coarse one),
so its numbers do not move when the body's default does.

**Still open**: the engine calls themselves, worth the other ~10 us a body at an every-frame rate:
not making them (fewer posed parts, a skinned crowd drawn from one buffer with no per-body nodes at
all) is a different renderer rather than a cheaper frame. — the light read and the
hand-material feeds are gated now, so what is left is the pose and behaviour scripts
(`player_model._animate_body`, the head look, the hand mirrors, `goblin_frame.cpp`'s frame); the ~1.9 cores the planner spends on a hundred strolls
that all go somewhere different; `_loot_look`'s `nearest_item` walk over every pile every five
ticks; and a per-body update LOD (full rate near and on screen, reduced out to a second radius,
frozen past it) — which this probe cannot measure, because its crowd stands 12 blocks in front of
the player, so it needs its own instrument. A run-to-run spread of ±30% was measured on the
development machine with the Godot editor open, so anything under about 1 ms needs the editor
closed before it is claimed.

### 8. Reach against the player's own
The goblin hits at 1.45 blocks three-dimensionally; if the player's own reach is nearer four,
the
goblin can only land a blow by walking into range and the fight is decided before it starts.
Pick
both numbers together.

### 9. Water and heights — done
Two halves, and in the end one story: a goblin that could not cross water could not be chased
into it either.

The PLANNER crosses water now. A wet column was refused outright (`is_usable`), because a cost is
not a wall and the old +0.6 surcharge had been read as "wade anyway" by a goblin that walked into
lava — so the refusal moved onto the cell, and the two liquids are separated where they can still
be told apart: water sets `Cell::wade` in `classify_block`, from the block's own `fluid_kind`.
A wadeable column is a legal step at `NavCosts::liquid` — 2 on top of a walk — so a two-cell
crossing costs six against a thirteen-cell detour, and a three-cell swim already loses to a short
dry way round. The price is only half of it: the SURFACE is now the liquid's own top, the level a
swimmer rides at. Descended to the floor, as the scan used to do, every way out of a pond is a
climb a step-up cannot make, so no route could use the water at all — which is exactly the
"thirteen blocks round a two-block puddle" a player would see.

In the water the body is the walker's. `_swim` holds the jump control (in water that IS the
stroke — the sim lifts a body on it, and lifts it again when it collides while swimming, which is
what carries it over a lip) and follows the route cell by cell through `_swim_along`, which skips
cells by horizontal distance alone: a swimmer is never STANDING on one, so `_walk`'s arrival test
would never advance and the body would push at its first wet cell forever. With no route it
paddles at the nearest dry column it can find (`_shore_from`, ringed out to `SHORE_REACH` through
the body's own `is_liquid_at`/`is_solid_at`, kept for a second), which is the way out of water it
was dropped into; and a chase's give-up clock does not run while paddling, so falling in a pond is
not the player becoming unreachable.

A target standing IN water is the one chase a route still cannot answer, because the goal's ring
anchors on dry ground. That chase is steered STRAIGHT AT instead: the route is dropped, the
wade/swim is the same steer as the last pace before a blow, and the look is the same ray the
reach is measured through, which water does not stop — so the blow lands in the pond as it would
on the bank. Once both are dry the planner is asked again.

The other half is the fall. `PlayerSim` already tracked a landing and queued it as a Fall source
through the same hurt window a blow uses, and the mob's body was DRAINING that queue and throwing
the answer away, so a ledge cost a goblin nothing. `MobBody::consume_damage` hands it back in
half-hearts, and `_take_hurt` is now the one place health comes off — a fist or the ground — so a
fall can kill, and a body killed that way drops what it was carrying.

`probes/probe_goblin_water.gd` digs a 5x5 pond two deep beside the player and watches a goblin
climb out of it onto the rim; drops one ten blocks and holds it to the 7 half-hearts the rule
owes; builds an island in the pond with a cell of water all the way round it and watches a chase
cross to prey standing on it; and finally puts the prey in the water itself, where the chase has
to wade in and swing.

### 10. Anger and flight have no tell
A pigman raises its arms when angry. A goblin looks identical calm or furious, and a sprinting
flee at 1.3× speed is the only sign it is running. A pose or an eye tint for anger and a
distinct
run for fleeing would communicate two whole rules without a tutorial.

### 11. Does a goblin that fled ever fight again
`FLEE_HEALTH` reads as a one-way latch and mobs do not regenerate, so a goblin that escapes at
five half-hearts may flee for the rest of its life and can only be killed by chasing it down.
Settle the design — heal slowly out of sight, or re-engage after a while — before more behaviour
is built on it.

## Structure, so the next mob is cheap

### 12. Mob attributes as data — done
Health, damage, speed, follow range, alert box and anger window live in `data/mobs.json`, the
way blocks, biomes, items and shaders do, and the walker reads the entry its own `MOB_TYPE`
names. The shape is the loot table's: a Godot-free parser (`src/core/mob_attributes.cpp` over
`schematic::parse_json`, so the parser is testable with no scene tree at all), a `Mobs` binding
for the file read and the struct -> Dictionary translation, and one load at startup beside the
loot tables.

Two decisions worth keeping. Every field is OPTIONAL, defaulting to the struct's own value, so
a new entry states only what it changes and is two lines rather than seven — while the goblin
states all six, because that file is the answer to "what is a goblin" and not a patch over a
script. And a file that cannot be a body is REFUSED with the field named (no health, a negative
blow, a zero speed, a window that runs backwards), leaving the previous entries in force: a
typo in a data file must not be a body with zero health in a live world.

In the native body the six constants stay as the fallback and nothing reads them in play:
`Goblin::apply_attributes` fills `max_health_`, `damage_`, `movement_speed_`, `follow_range_`,
`alert_box_` and the anger pair from the registry in `_ready`, and every use site reads those.
So a missing file, an entry that leaves a field out or a DLL from before this existed all fall
back to the numbers the goblin was tuned with, and tuning is a diff in the data file.
`probes/probe_mob_attributes.gd` is the end-to-end half: a spawned body runs with the file's
numbers, and with a RELOADED file's — which a body reading its own constants would fail.

### 13. A mob base out of the goblin body
The script now holds health, the hurt window, knockback, anger, chase, flee, gathering and the
planner steering. Every item above lands in it. Extract after the correctness work, so the base
is
cut from behaviour that is already right.

### 14. Guards on the egg
Spawning into a block, on a liquid, in mid-air, or inside the player's own feet; a short use
cooldown so one click is one goblin; whether the egg is consumed. Trivial, and the first thing
anyone tries.

### 15. Measure a pack before optimising it
Ten angry goblins each raycast every tick and plan with a 20,000-expansion budget. Nobody has
measured that. A probe that spawns ten and reports the per-frame cost comes first; if it is
expensive, throttle the sight check and share one plan per pack with offsets.

## Added after this list

### 16. Looting — done
A goblin with an empty main hand that notices a dropped pile — eight blocks flat, two of height,
scanned four times a second even while it is walking a stroll — turns its head to it, asks for a
route with the pace table's own `loot` state (1.1x the walk, and `walk_to` copies the state into
`_plan_role`, so `nav_trace` labels the errand `loot`), walks there, takes ONE item into its main
hand and raises that arm until the item is in front of its face for three seconds. A tool stays
in the hand for good and is dropped with the torch when the body dies; anything else is thrown
back down in front of it. A full main hand stops the scan: one carried item, no inventory and no
UI, and the kept tool changes no damage and mines nothing — it is CARRIED.

**A tool is whatever the registry's `tool` object says**, and a sword and a torch say so
(`data/items.json`: a class of their own, no tier and hand speed, so nothing about mining moves
and this keep/drop rule is the only reader). A torch is the one item whose kept hand is not the
main one: with a free offhand it goes there — the hand a torch-bearing goblin's own torch lives
in, drawn by the same holder and lit by the same light pass — and a body that already carries one
keeps the next in its main hand.

What the hand is DRAWN in is the player's own rule, because an item hanging dead straight at a
side does not read as held: the shoulder pivot (`HeldArmPivot`) sits on `arm2` — the arm this
body holds things in — and tips it 18 degrees forward while the hand is full, with the walk's
swing halved over that same arm. The inspection lets the pivot go for its three seconds: the 80
degrees is the arm's angle from rest, and composed over the held turn the hand would end up
above the face.

Two things here are worth keeping for the next mob. **"Looks at it" is a pose, not a head** —
the neck pitches 40 degrees down and an item hanging at the side is 70 below the head, so the arm
has to come up, and the AnimationTree rewrites that arm's rotation every frame: the pose is
written OVER the clips, on the frame after the tree has stepped (its `process_priority` puts it
first), so the legs keep settling and the body keeps breathing while the arm is held. Stopping
the tree for it — the first thing this did — left a goblin standing halfway through a step for
three seconds, because it takes its item at the end of a walk. The head still tracks, and the
release hands the arm back to the clips where they got to. No second shoulder pivot, because that changes the
arm's node path and `_clip_for_rig`'s part map, while freezing the tree cannot break a clip
path. **The reject is remembered by POSITION, not by a node** — `spawn_at` builds a new body and
a merge can replace it, so the ten-second ignore window is a point and a deadline. **...and a
pile the errand is following is remembered by ID, not by a point.** Every pile in the
native `DroppedItems` node gets a stable id that survives a merge; `nearest_item` returns it and
`item_position` answers where it is now, which is what stops a goblin walking to the snapshot
while the body rolls or falls away from it. `_loot_repath` replaces the route once the live
position has moved `LOOT_REPATH_MOVE` (0.1) from where that route was asked for, at most once
every `LOOT_REPATH_TICKS` (10); the take names the same id, so a nearer pile that appeared
during the walk is not taken instead. If the id disappears, the errand ends WITHOUT remembering
the point — the survivor of a merge may be a step away, and the old point memory was hiding it
for ten seconds (`nav_trace` 2026-11-27 21:26).

**...and there are two POSITION memories left, neither of them for a moving pile**: a reject is
remembered WIDE (`LOOT_IGNORE_REACH`), because the item is thrown back with a scatter and the
pile it makes is not exactly at the hand it left, while a pile the body walked to and could not
take is remembered at `LOOT_FORGOTTEN_REACH`, its own point, so a reachable neighbour is not
hidden with it. An empty take no longer writes either memory: it ends the errand and asks again
on the next scan.

**...and a pile outranks a stroll.** The scan used to return while a route was in hand, so a
goblin walking a stroll noticed nothing until the stroll ended. It now scans every
`LOOT_SCAN_TICKS` (5, a quarter second) while walking too; `_start_loot` abandons the stroll's
route or plan before asking for the errand, because `walk_to` refuses a second job.

**...and the reach gate and the take are ONE window.** `_loot_travel` decides a pile is in reach
with `LOOT_REACH` and `LOOT_TAKE_HEIGHT` measured from the feet, so `take_one` is asked from the
feet with those same two numbers. It was asked from `feet + 0.5` with `LOOT_TAKE_HEIGHT + 0.2`,
which puts its floor at feet - 0.9 against the gate's feet - 1.2: a pile in that 0.3 band passed
the gate and was invisible to the take, so it answered nothing while the pile was still lying
there. A dropped item rests on the floor, so a goblin on the
ledge above one is in exactly that band (`nav_trace` 2026-11-27 22:32: pile y 248.03, feet 249.00,
1.0 flat away, and the body stood there for nine seconds with `route=0/0`, `wish=(0.00, 0.00)`).
One origin and one pair of numbers is the fix, and `probes/probe_goblin_loot_run.gd` pins a pile
0.97 below the feet going into the hand.

The other half of the same mistake is in the pair above it: the scan notices a pile up to
`LOOT_LEVEL` (2.0) below the feet while the gate and the take reach only `LOOT_TAKE_HEIGHT`
(1.2), so a pile between those is one the body walks to and cannot have — a floor below a ledge it
cannot step down to. Its column is the column it is standing on, so no further walk lowers it, and
waiting out `LOOT_ERRAND_TICKS` there is ten seconds of a goblin standing on an item it can see.
So the errand ends after `LOOT_NEAR_MISS_TICKS` (one second) instead — and only once the walk is
OVER (`_route` empty and `_job` 0), because a route still in flight is a descent that has not
happened yet and cutting it short would be the same bug wearing the other face. The spot is then
remembered at `LOOT_FORGOTTEN_REACH`, the pile's own point, so a reachable neighbour is not hidden
with it. Stepping down to the pile's level was the other way to make the two agree; the plan
already targets the pile's own column, so the walk does that whenever the terrain allows and this
clock only covers the case where it does not.

The one C++ change is the tool query (`BlockTextures.is_item_tool`, the registry's own
`is_tool`, since nothing on the script side could answer it), and the methods on
the native `DroppedItems` node are the only new search: `nearest_item`, `take_one` and
`item_position`, which share one loop and one `_set_count`. That `_set_count` is the trap the task was worth writing down:
`_join` already rebuilt a pile's size, boxes, shape row, mesh scale and pop for a new count, and
a decremented pile that keeps the old body is drawn and solved as the size it no longer is.
`probes/probe_goblin_loot_run.gd` pins the state machine and `probes/probe_entity_light.gd` the
second hand's light; `docs/gui-notes.md` holds the holder and the pose.

### 17. Sleeping a crowd - done

A goblin with no route, no plan in flight, nobody to fight, standing on the ground and with no
player within `SLEEP_RADIUS` (40) runs neither its 20 Hz decision layer nor its sim step. The
radius is 40 and not the reference's 32 because a goblin's own follow range is 35: sleep has to
begin outside the range it can notice a player in, or a sleeper would only stand awake under
another name. A body stands about for `SLEEP_IDLE_BEFORE_PARK` (5 s) before it parks at all, and
then is woken for a full-rate window every `SLEEP_WAKE_EVERY` (20 s) for `SLEEP_WAKE_FOR` (2 s),
capped at `MobCrowd.WAKE_SLOTS_PER_FRAME` (8) bodies on any one frame:
Paper's `wake-up-inactive` (100 ticks every 400 for monsters, 8 a tick), which is what keeps a
distant crowd moving in glimpses instead of standing frozen. The wake conditions are a route, a
plan in flight (`_job`), an enemy, a player inside the radius, and damage -- the last drained
while parked, because `_take_hurt` is both what makes a hit mean something and what puts the
attacker in `_enemy`.

The numbers are the probe's, and its `mc window 40` arm is the same policy: at 100 bodies parked
64 blocks off, 0.43 ms of physics for the window against 0.35 for parking them outright and 1.34
for the awake crowd -- 11-15 us a body, 75-80% of the physics frame. Two of the reference's
numbers are deliberately not ported: its 128-block despawn distance buys nothing here (measured at
baseline, because everything that far is already parked) and its one-tick-a-second rate buys
nothing either (0-12%, unexplained and not claimed).

The traps, each paid for in the probe: `_job` must be part of the awake test, because a plan in
flight is claimed in `_steer` and a parked body never runs it; a body parks only standing, or one
caught mid-fall would hang in the air until its next window; the player node is cached and
re-resolved when it goes away, because the distance test runs every frame for every body; and the
asleep count is a counter the bodies report (`MobCrowd.note_asleep`) rather than a walk of the
group. F3's `Asleep: N / M` reads it against the bodies the batch is drawing, so a crowd's
physics can be seen to be paying for nothing rather than argued about.
`probes/probe_goblin_swarm.gd` carries `--game-sleep`, which checks this path on the game's own
code (`asleep_n`, `crowd_asleep`, and the wake row), while its other arms disable the policy
(`no_game_sleep`) because they price the awake body.

### 18. The shared per-tick poll - done

Every goblin resolved the player (`current_scene.get_node_or_null("Player")`) and the dropped-items
node (`/root/Main/DroppedItems`, four times a second through `_start_loot`) itself, per tick.
`MobCrowd.poll_tick()` resolves them once per physics frame for the whole crowd -- the shape
`push_tick` already had, first caller wins and the rest of the frame is a no-op -- and the bodies
read `poll_player`, `poll_eyes` (the player's own `get_aim_origin`, so a crouching player is looked
at where the eyes are) and `poll_items`. Measured with `probes/probe_goblin_swarm.gd`'s
`shared poll` arm at 100 and 189 bodies: 6-9% of the physics frame, ~1-2 us a body, and nothing
visible -- the distance a body measures is still from its own feet, which is the part a shared
pass cannot take.

It is deliberately small, and the arms say why: `gaze off` deletes the watch for 18%, which is not
a trade, caching the player node alone measured nil, and demoting the layer's cadence (10 Hz
ticks, 5 Hz decisions, Paper's 1 Hz) measured flat-to-worse. The layer's cost is per-body WORK,
not per-body lookups, so the hoist can only reach the slice that is shared. The one check that it
is live rather than silently dead: the probe prints `poll_gap`, the distance from the player's feet
to the crowd's cached eye point, which reads 1.62 while the crowd is parked and while it wakes.
A parked body does not even ask -- its only shared input is the player's node, which it holds.

### 19. The parked body's ground check - done

A body nobody steps is not collided either, so when the block under a parked goblin is mined out it
used to hang in the air until its next wake window -- up to twenty seconds. It now re-reads the
block under its feet every `SLEEP_SUPPORT_EVERY` (0.5 s), through `MobBody.is_solid_at`, which is
the same predicate its own collision uses (a liquid is not support), and opens its wake window
straight away if that answer is no. The read is staggered when the body parks, so a parked crowd
does not all probe on one frame, and it is the ONLY world query a parked body makes: one call every
half second, against the ~5.5 us a frame that keeping the sim step alive for gravity would cost.

Checked with `probes/probe_goblin_swarm.gd -- --support`, which parks a crowd of 12 out of range,
digs the 3x3 at each body's own level out from under it, and then measures: 12 parked, 12 woken,
first wake 0.04 s, last wake 0.58 s, `landed=12` after 0.94 s, `fell=3.00` -- every body woke,
fell and landed, and 11 of the 12 were parked again by the time it was measured, which is the
policy working as intended rather than a body that stayed awake. Two harmless traps this mode had
to get past: a single removed block leaves a 0.6-wide body standing on its neighbours' blocks (so
the hole is 3x3), and a body only parks after `SLEEP_WAKE_EVERY` (20 s) of nothing to do (so the
mode waits for the whole crowd instead of for a fixed time).

The negative control is the same run with each body's probe pushed to 3600 s:
`-- --support --no-support` reads `still_parked=12`, so what wakes them in the positive run is the
support check and not some other side effect of the removal.

### 20. The sleep tiers - done

Three numbers were turned after watching it in game, and each is one constant:

- `SLEEP_IDLE_BEFORE_PARK` (5 s, was the same counter as the 20 s period): a body parks five
  seconds after it runs out of things to do instead of twenty, so the saving arrives after a fight
  rather than half a minute later. A body that has parked once re-parks as soon as its glimpse ends
  (`_sleep_slept`), so the duty cycle stays 2-in-20 rather than becoming 2-awaited-5.
- `SLEEP_WAKE_FOR` (2 s, was 5): the glimpse is halved. A glimpse nobody can see at 40+ blocks costs
  what one they can does, so this is the cheap half of the window: measured at 100 bodies, glimpsing
  was 0.43 ms of physics against 0.35 for freezing outright, ~4 us a body.
- `SLEEP_FREEZE_RADIUS` (72): tier two. Beyond it a body is frozen outright -- no window, no wake
  slot -- because at that range a glimpse is a handful of pixels. One constant on purpose: `INF`
  restores the glimpsing behaviour everywhere in the file, and `SLEEP_RADIUS` freezes every parked
  body, which makes the far half a one-line revert either way.

The support probe and the damage drain run in both tiers (`_sleep_hold`), so a frozen body still
wakes when its floor is mined out or when something hits it; the wake window is the mechanism in
both cases, and a frozen body has no glimpse to wait for, which is why losing support sets one.

Measured with `probes/probe_goblin_swarm.gd -- --tiers --n=100`, which lays out a hundred bodies,
moves the player to a set distance, holds the crowd idle (a strolling body has a route and never
parks) and samples the whole physics frame over 24 s:

| player at | tier | parked avg | asleep avg | physics |
|---|---|---|---|---|
| 31 blocks | none (inside the awake line) | 5/99 | 4/99 | 2.43 ms |
| 51 blocks | window, 2 s in 20 | 87/99 | 81/99 | 1.48 ms |
| 97 blocks, `SLEEP_FREEZE_RADIUS = INF` | window | 82/99 | 79/99 | 1.57 ms |
| 97 blocks, shipped | frozen | 95/99 | 95/99 | 1.10 ms |

So the two tiers are worth their own numbers: the window is most of the saving at 51 blocks (2.43 ->
1.48 ms), and the freeze tier is a further 0.47 ms out at 97, which is why it is one constant to
revert. Two things this measurement had to be taught: the asleep average under the window is ~82%
and not 90%, because the 8-a-frame slot cap against a 2 s window keeps about a fifth of a far crowd
awake at any moment; and a live crowd cannot be measured without holding it idle, because goblins
stroll and one of a hundred will walk the whole way to the player during a 24 s window.

### 21. The crowd's awake budget - done

`SLEEP_RADIUS` (40) was a hard gate: seventy goblins inside it were all awake no matter how idle,
because the radius was doing a budget's job. The crowd now decides instead.
`MobCrowd.SLEEP_BUDGET` (24) is how many bodies may stay awake at once; `MobCrowd._refresh_cutoff`
ranks the registered sims by distance to the player every 0.2 s and publishes
`sleep_cutoff`, the distance of the twenty-fourth nearest. A body's awake line is then
`min(SLEEP_RADIUS, sleep_cutoff)` -- the far line still parks anything beyond forty whenever it is
idle, and the budget only ever moves the line CLOSER -- so one goblin at forty blocks keeps
strolling (a crowd that fits the budget reads `INF` and behaves exactly as before) while the
seventieth does not get to stand awake at the player's shoulder because he is inside the radius.

Three things that are load-bearing:

- **The hysteresis is on the way out only** (`SLEEP_HYSTERESIS`, 2 blocks): a body parks past
  `line + 2` and, being parked, wakes as soon as it is back inside `line`. The ranking moves as the
  player walks, and without the gap a body standing on the line flaps every refresh.
- **Parked bodies refresh the poll too**, which they deliberately did not before. The ranking is
  what tells a parked body that the player has come close enough for it to be one of the budget's
  nearest, and once the whole crowd is parked there is no awake body left to refresh it -- so the
  order in `_physics_process` is poll, then sleep, not the other way round.
- **A packed crowd has a small cutoff.** In the measurement below, sixty-nine bodies in a grid
  about five blocks across put the twenty-fourth nearest at ~2 blocks, so only the outer ones clear
  `line + 2` and park.

Measured with `probes/probe_goblin_swarm.gd -- --tiers --n=70 --at=2` (the player standing in the
middle of the crowd), whole physics frame over 24 s, same run twice:

| `SLEEP_BUDGET` | parked | asleep avg | physics |
|---|---|---|---|
| 1000 (what the radius alone did) | 0/69 | 0/69 | 2.22 ms |
| 24 (shipped) | 22/69 | 23/69 | 1.80 ms |

0.42 ms of a 2.22 ms frame, nineteen percent, and the F3 row moves from `Asleep: 0 / 69` to
`Asleep: 22 / 69`.

**The trap the budget made visible: a parked body is still in the crowd's push solve.**
`Bodies.push_pairs` answers a velocity per body and `MobBody.push` ADDS it, and a parked body never
steps, so every frame's push stacked in a velocity nothing integrated. In game that reads as
goblins running on the spot -- the pose is the sim's velocity, and the body does not move -- and as
goblins flung across the scene when they wake, receiving twenty seconds of pushes at once. The
crowd now keeps the parked sims in a set (`MobCrowd._parked`, reported through
`note_asleep(on, sim)`), leaves them in the solve as OBSTACLES and skips applying their delta, and a
body is not parked at all until its own speed is under `SLEEP_STILL_SPEED` (0.1), which is what
stops a body being frozen mid-knockback. Measured with the same probe, which now reads the fastest
parked body's speed: `parked_speed=3.60` without the skip against `parked_speed=0.10` with it (0.10
is the guard's own threshold, i.e. a parked body carries no speed of its own). It is not more because the crowd is packed: the budget's
line sits two blocks out, so most of a tight crowd is inside it. A spread-out crowd parks more of
itself for the same budget, which is the right way round -- the bodies near the player are the ones
worth paying for.

### 22. Reading the crowd's cost in the game - done

Every probe state measured 15-20 us a body, and a real game was costing ~43 us, which no synthetic
crowd could reproduce. The F3 screen now reads the number itself: `MobCrowd.profiling` (switched on
by `debug_screen.cpp` while it is open and off again when it closes) makes each body add the wall
clock its `_physics_process` took, the first body of a new physics frame rolls the finished total
into `profile_usec`, and the screen draws `Goblins: N us (X us x M awake)` under the `Asleep` row.
The reading is high by the two clock reads it costs itself, ~0.2 us a body, and nothing pays for it
with the screen closed.

The probe reads the same counter (`--tiers` prints `goblin_us` and `per_awake_us`), and that is what
made the earlier head-scratching worth it: at 69 bodies with about 50 awake it reads
`goblin_us=612 per_awake_us=12.2`, against a physics step of 1.53 ms. So the bodies were never
43 us each -- **the step was**. The `n=0` reading of 0.01 ms that "proved" there was no world floor
was taken with the crowd's area never visited, so its chunks were not loaded; at the crowd the world
does its own physics work, and that is the difference between a per-body figure of 12 us and a
per-body figure of 31.

Which means the question "is it the world or the mobs" is now answerable in one glance rather than by
argument: a big `Physics time` with a small per-body `Goblins` figure is the world, and the other way
round is the crowd.

### 23. What the world costs with no goblins - done

The counter made the puzzle worse before it made it better: 69 goblins' bodies read 612 us of a
1.53 ms `TIME_PHYSICS_PROCESS` step, and an empty area's 0.01 ms could not be subtracted from it
(the empty area had no chunks loaded). So `probes/probe_goblin_swarm.gd -- --world` boots the same
world, stands the player where the tiers mode stands its crowd, settles the streamer twice and times
the step with nothing alive in it but the player: **0.03 ms**, and a wall clock around the tick's
script callbacks says **3 us**. The world is not the leftover.

What was: `TIME_PHYSICS_PROCESS` over-reports. The probe now brackets a tick with two marker nodes
(`process_physics_priority` -2000 and +2000, `tick_us` in the output), and on the same window as
the monitor it reads 689 us where the monitor reads 1.68 ms; with no goblins 3 us against 0.03 ms.
The bodies' own counter and the wall clock agree with each other (618 of 689 us, 16 us an awake
body), and the monitor is 2.4x both. So the 43 us a body a real game appeared to pay was the
monitor's inflation, not the goblins' cost, and `docs/ui.md` says so beside the row. The row's
shape is still worth having -- a step that is large is a step that is large -- but nothing should
be priced off its absolute value.

### 24. A look does not survive going to sleep - done

A sleeping crowd stared at one spot, then snapped its heads back and stared again. The trace
(`probe_goblin_swarm.gd -- --tiers --n=6 --at=45 --head`, one line per change in a body's head
state) shows why: a parked body runs no ticks, so the glance it was holding when it parked is
**held for the whole sleep** -- `looking=true look_ticks=15` frozen for twenty seconds -- and then
released on the first waking tick, when the glance clock finally runs down. The target is also the
world as it was when the body parked, so it can point at nothing at all by the time it is released.

Three changes. `_set_asleep(true)` clears the look and its clocks (`_look_ticks`, `_gazing`), so a
body parks looking straight ahead and wakes with nothing to snap back from. `goblin_model.cpp`'s
return to rest gets its own ease, `HEAD_REST_EASE` (0.12 s) against the 0.02 s a tracked look uses:
a 40 degree return was landing in two frames at the tracking rate, which is the "snap" itself. And
the trace (`--head`) stays in the probe, because it is the only way to see a head whose owner is
running no ticks.

What this is not: the head still turns and eases while parked (the model's `_process` runs; only the
tick layer stops), which is what keeps a parked body from freezing as a statue mid-glance.

### 25. The F3 physics row stopped being the engine's monitor - done

`TIME_PHYSICS_PROCESS` over-reported by 2.4x (1.68 ms against a 689 us wall clock on the same tick
at 69 goblins, 0.03 ms against 3 us with none), which is why a dozen passes over the crowd never
moved the number: it was not measuring them. It is retired the way `TIME_PROCESS` was, and the row
now reads what it always claimed to. `debug_screen.cpp` owns two marker nodes -- `TickClock` at
`process_physics_priority` -2000 and `TickEnd` at +2000 -- so the difference between them is one
physics tick's script callbacks: every goblin, the player, the crowd node and the engine's dispatch.
They are added when the screen opens and freed when it closes, so a closed screen costs nothing, and
the row averages the last half second (`TICK_WINDOW`, ~30 ticks) because one tick at 20 refreshes a
second is a jitter rather than a reading. Verified end to end on a real `Main.tscn` with the screen
opened from a probe: `Physics time: 0.003 ms` against `0.095` from the monitor it replaced in that
first second, with the marker count going 7 -> 9 -> 7 on open and close.

The lesson worth keeping: a row that never moves is evidence about the instrument before it is
evidence about the game. `TIME_PROCESS` had already been removed for the same failure (8 ms inside a
3.50 ms frame) and its neighbour was assumed fine because it once matched an independent
measurement -- it matched a measurement taken through the same monitor.

### 26. A parked body's frame is budgeted - done

The first real readings off the new physics row: 103 bodies, 66 asleep, `Goblins: 900 us`, physics
1.1 ms. Dividing that up says the parked ones were not free -- 66 x ~4 us is a quarter of the
goblin row, spent on a `poll_tick` call, a `distance_to` and a `get("sleep_cutoff")` every frame for
a decision that cannot change more often than the crowd re-ranks it, five times a second.

So `_frame_body` returns early for a parked body whose `_sleep_check` has not come due
(`SLEEP_CHECK_EVERY`, 0.1 s), and `_sleep_hold` still runs every frame inside that branch -- which is
the damage drain, the one thing that has to be every-frame or a hit waits for the check. An
`_enemy` anywhere skips the throttle entirely: a body that has been hit is a body that is awake.

Measured with `probes/probe_goblin_swarm.gd -- --tiers --n=70 --at=45` (player 46 blocks out, 44-46
of 69 asleep), same window and same crowd either side:

| | bodies' own time | tick |
|---|---|---|
| every frame | 571 us | 646 us |
| budgeted | **425 us** | **496 us** |

-146 us of body time, -150 us of tick, a quarter of both, and the parked bodies went from ~5 us to
~1.5. The `--at=2` run (player among them, 27 parked) is unchanged at 595 us, which is what it
should be: there the cost is the awake bodies, and they are already at the probe's 14-19 us.

### 27. A parked body still wakes on the frame the player arrives - done

The 10 Hz check was worth a measurement before it was worth a rollback, so
`probes/probe_goblin_swarm.gd -- --wake` parks a crowd past the line (46 blocks), walks the player in
at 0.02 blocks a frame, and times every sleeping body from the frame its own line is crossed to the
frame it is awake. Twenty bodies, all inside the sleep budget so none stays parked for being
outranked.

First run, against the plain 10 Hz throttle: **71 ms mean, 131 ms worst**, one body in ten going a
whole period. A mob that does not react for a tenth of a second is a mob you can walk past, so the
throttle got a second condition rather than a smaller period: `SLEEP_NEAR_MARGIN`, how far outside
its line a parked body may be and still skip frames. Inside the margin the throttle is dropped and
the body is checked every frame; outside it, at a sprint (5.6 m/s) the player needs four tenths of a
second to close four blocks, which the 10 Hz check finds with plenty to spare. The constant is 4 and
not 6 because the margin decides how many parked bodies pay full price (a crowd sitting exactly at 6
read 509 us against 425 for the plain throttle).

Same probe after: **5.6 ms mean, 14.5 ms worst**, 14 of 15 bodies inside the first 25 ms bucket --
a frame or two, which is the crowd's own wake work and not the check.

The cost side, A/B on one setting (`--tiers --n=70 --at=60`, where a margin past every distance
turns the throttle off entirely, i.e. the body before this change):

| | bodies' own time | tick | parked |
|---|---|---|---|
| throttle off | 624 us | 715 us | 59 |
| throttle on | **445 us** | **518 us** | 51 |

So the saving is intact where the crowd is further out than the margin, and the wake is one frame
where it matters. The `parked_speed=0.23` that run reported against 0.09 everywhere else is item 28:
it was not the crowd's push at all.

### 28. A parked body cannot be moved, and does not keep a velocity - done

`parked_speed` read 0.09-0.10 in every run and 0.23 once, and the crowd's solve already skips the
sims in its `_parked` set, so the push was not the source. `probe_goblin_swarm.gd -- --slip` prints
the frame a PARKED body's speed crosses `SLEEP_STILL_SPEED`, and whether the crowd has that sim in
`_parked` -- a body in the set that gains speed is a push reaching it anyway, one that is not is a
body the crowd was never told about. Neither printed, which is what sent the search to the state
machine instead:

- **The support probe's window left `_asleep` set.** `_sleep_hold` opened `_sleep_window` when the
  ground went out from under a parked body, and the window branch of `_sleep_frame` returns false
  (run the frame) without clearing the flag -- so for those two seconds the body was STEPPING,
  falling, while every reader still saw it as parked. It is also why the crowd would not push it
  while it fell. It now calls `_set_asleep(false)` with the window: the fall is the sim's, being
  awake is the flag's. That 0.23 was a body in that window.
- **A body kept the velocity it parked with.** Nothing integrates a parked body, so the 0.09 it had
  when it parked stayed for the whole sleep -- forever, in the 0.09 readings -- and the pose reads
  velocity, which is the "running in place" look at a speed too small to see moving. `_set_asleep`
  clears it where the body parks (`push(-v)`, which is exact since `push` adds), so a body woken
  later starts from rest instead of from whatever it had twenty seconds ago.

Both are the state being made true rather than a check being added: what is parked has no velocity,
and what is moving is not parked.

Where the clearing sits is not a detail. `probe_goblin_swarm.gd -- --shove` shoves a body and then,
on the same frame, parks it -- the composition the clearing has to survive -- and with the clearing
in `_set_asleep` that read `shove=0.49 parked_with=0.00 woke=true moved=0.00`: the hit was thrown
away by the very call that ended the sleep, and the body stood there awake and still. The clearing
now runs at the END of `_sleep_hold`, after the support pass and only for a body that is still
parked and has no enemy: a hit that lands on the parking frame sets `_enemy`, that wake is what the
hit is owed, and nothing is left to clear. An ordinary policy park never reaches that frame anyway,
because `_sleep_parked` refuses a body with an enemy and the guard refuses one moving faster than
`SLEEP_STILL_SPEED` -- but the setter no longer has the power to discard a shove, which is what the
probe pins down. Both cases read PASS now: six parked bodies punched one after another, all six woke
and moved 0.86-4 blocks; and the forced shove-then-park keeps `parked_with=0.54` and moves 1.28.
The cleanup is unchanged: `--tiers --n=70 --at=60` is still `parked_speed=0.00`, bodies 386 us and
the tick 463 us.

Measured after, same configs: `--tiers --n=70 --at=60` reads `parked_speed=0.00` (was 0.09-0.10)
with bodies 419 us and the tick 494 us, so the throttle's saving is untouched; `-- --wake` reads
5.5 ms mean and 8.1 ms worst, so waking is untouched. `-- --support` is FAIL on this run and it is
the probe's own preconditions, not these changes: only 6 of 8 bodies parked, and only 1 of the 6
dropped the 0.5 blocks its `fell_all == parked` clause wants. What the mode does show is the
behaviour under test -- all 6 parked bodies woke within 0.30 s of their ground being removed.

### 29. A shove always wakes the body, wherever it came from - done

`apply_knockback` takes the punch's damage and shove at any range, but names the attacker `_enemy`
only inside `AGGRO_RANGE` (16). `_enemy` is one of the four wake conditions and the parked
throttle's bypass, so a hit from outside that range woke nothing -- and a parked body runs no sim
step, so the shove it had just taken was a velocity nothing would ever integrate. It stood there
with the knockback on it for as long as it stayed parked, which is forever in the frozen tier.
`probe_goblin_swarm.gd -- --shove`'s third case parks a grounded body, moves the player past both
`AGGRO_RANGE` and `SLEEP_FREEZE_RADIUS` (95 blocks), and hits it from that far point -- the shape
the game's own call has, `apply_knockback(player.position)`. Past the freeze radius on purpose:
inside it a parked body's glimpse window spends the shove on its own, so a run at 57 blocks moved
2.34 on a window and hid the bug.

Before: `dist=88.7 enemy=false shove=0.57 woke=false moved=0.00` -- the bug exactly, a shove on a
body that does not move. The fix is at the one place a hit enters: once `_sim.shove` has landed, a
parked body is woken there, with the same `SLEEP_WAKE_FOR` window a support break opens (so the
shove has two seconds to be spent before the body may park again), and only the ANGER stays ranged.
After: `dist=90.5 enemy=false shove=0.50 woke=true moved=1.07`. A resisted shove still wakes
nothing: the wake sits after `_sim.shove` answers true, so a hit inside the hurt window is neither
knockback, damage, nor a wake, as it was already neither of the first two. Cases A and B are
unchanged -- six parked bodies punched one after another all woke and moved 0.94+, and the forced
shove-then-park keeps `parked_with=0.57` and moves 2.45.

### 30. A cost ladder for a crowd, and the NaN neck it found - done

Every number this plan has quoted for a crowd is a difference between two whole states (`wander`
against `--world`, an arm against `baseline`). What was missing is the bottom-up one: a hundred
meshes, and then one subsystem at a time. `probe_goblin_swarm.gd -- --ladder` is that: one crowd,
reset onto the same grid between rungs, each rung a prefix of the script's `_frame_body` (the last
rung CALLS it, so the top row cannot drift from the game), read at 12 blocks and at 60. 100 bodies,
9 s a rung:

```
spot  rung   physics_ms  step    process_ms  parked
-     empty      0.02    --         9.02       0
12    mesh       0.14    --        12.25       0
12    step       1.02   +0.88      11.84       0
12    tick       1.75   +0.74      12.70       0
12    steer      2.07   +0.32      12.10       0
12    crowd      2.47   +0.40      12.44       0
12    plan       2.97   +0.50      12.30       0
12    sleep      2.40   -0.57      12.34      44
60    mesh       0.13    --        11.73       0
60    step       1.06   +0.93      11.54       0
60    tick       1.68   +0.62      11.90       0
60    steer      2.25   +0.57      12.58       0
60    crowd      2.50   +0.25      13.33       0
60    plan       3.40   +0.89      12.64       0
60    sleep      2.19   -1.20      13.80      63
```

A hundred goblin meshes with their textures do not step, so their own row is 0.14 ms of physics; the
cost of a drawn crowd is on the process side, and it is priced by the arms and the session below,
not by subtracting two rows taken minutes apart.

**The rung column above is a record of one run, not a set of shares, and it must not be read as one.**
The rungs are measured in sequence, so every later rung inherits a machine that has been running
longer -- the `empty` row of three consecutive runs read 7.60, 11.43 and 9.02 ms of process, and
every rung moved with it, `step` included, which no change of ours can touch. The arithmetic says so
out loud: that run puts `step` at +0.88, while the alternating arms price the whole simulator,
deleted, at **0.35-0.40**. Roughly half of every `+n` in the table is drift between the row it was
measured on and the row above it, so the ladder answers WHAT a subsystem costs in sequence and the
arms answer HOW MUCH. Its deltas are inside the run's own spread; the shares below are not.

**The arms** (`--switch-arms`: one crowd, one standing `sim` state, every arm twice in alternation so
drift lands on both sides, 98 bodies, 6 s windows), in `physics_ms`, round 1 / round 2:

```
baseline          1.77 / 1.82     the body exactly as the game runs it
steer off         1.59 / 1.34     the decision layer: collision probes, hops, route bookkeeping
ticks off         0.92 / 0.74     the 20 Hz layer AND the crowd's push (see below)
pos off           1.62 / 1.25     the frame's position write, in both places it happens
step on tick      2.31 / 1.71     the sim CALLED once per tick instead of once per frame
step off          1.50 / 1.39     the sim deleted: gravity, the resolver, the reset
idle 10 hz        2.29 / 1.91     an idle body handed its owed time every 100 ms
sleep             0.36 / 0.43     the game's own sleep policy, disabled for every other arm
gaze off          1.31 / 1.64     the look at the player
loot off          1.48 / 1.23     the loot scan
plan off          1.81 / 1.43     the wander and its planner asks
shared poll       1.26 / 1.65     the crowd's shared player/eyes/items poll
```

What survives that spread: **the simulator is 0.35-0.40** (`step off`), **the frame's position write
about 0.3** (`pos off`), **the sleep policy is the only thing that clears it by a factor** (0.36-0.43
against 1.77-1.82, i.e. a quarter of the crowd for the 74 it parks), and **`ticks off`'s 0.83 is not
the tick layer**: timed directly (`-- --tick-prof`, wall clock in the probe's own subclass) a body's
`_advance_ticks` is **10.2 us a call**, which is ~0.12 ms a frame at this crowd -- gaze 2.3 us of it,
the loot scan 1.3, the enemy check 0.6, plan expiry 0.6. The rest of what that arm removes is the
crowd's mutual push, which hangs off the same call. The decision layer lands between 0.2 and 0.4 and
is not separable from the spread; `plan off`, `gaze off`, `loot off` and `shared poll` do not move
it at all. `idle 10 hz` -- the same ticks handed over in half the calls -- reads *worse* than
baseline, twice, which is the useful answer: this layer's cost is per TICK, not per call, so
half the calls saves nothing.

A body's whole `_physics_process` is **~10 us per physics frame**, and that is the number that
matters: about 4.5 us of it is the 20 Hz GDScript layer (10.2 us a call, roughly one call every three
physics frames) and the rest is the sim, the position write and the frame itself. Everything the
arms can see is a slice of that ~10 us, which is why the instrument, not the code, is the limit here.

**Out of the rungs entirely, the session** (`-- --session`: the real `Main.tscn`, 98 goblins in view,
the player walking 40 blocks at a time so the world streams, 40 s a run) puts the crowd in a frame
that is also doing the world's work. With the crowd: 7.5-7.8 ms. With nobody in it: 4.2. The batch's
own clock (the counter F3 reads) splits the difference: **0.94 ms** is the whole body pass, pose AND
draw, 9.6 us a body. The bare-host run -- the same 98 bodies with no per-body model tree -- reads
**5.1 ms**, so **~0.9 ms** is the bodies' own simulation plus frame and **~2.4 ms is the model tree**
the native batch has made redundant. Two controls keep that from being another drift story: the bare
run draws exactly the empty world's 310 calls (nothing was drawn) and reports the same `goblin_us`
(1251 against 1266, so the bodies were still stepping). The pose RATE is not the lever -- every
frame, 30 Hz and never read 7.7, 7.4 and 7.0 ms -- and neither is visibility: 76 bodies behind the
camera cost 34 us each against 36 in front. What is left to win in a crowd is the node tree.

The obvious way to take it does not work, and the attempt is recorded so it is not repeated: take
the model OUT of the scene tree for a batched body, and let the pass place it from its owner. Two
things stop it. 1) `goblin_model._exit_tree` gives the body's slot back, so `remove_child` empties
the batch: the frame reads 5.56 ms with `body_us=0` and the empty world's 310 draws -- 98 goblins
that are simply not drawn, which is not a win. Guarding that unregister gets a frame that spends ONE
SECOND inside the batch's own call (`body_us=1009963` over 39 frames) and then segfaults. And the
leak report at exit from the unguarded run is the number to keep: `588 RID allocations of type
Instance`, 98 x 6, still allocated with the models out of the tree -- so the rig's render instances
are NOT freed by leaving the tree, and the 2.4 ms is not a matter of parenting.

What does recover part of it is the MESH, not the node: `goblin_model._free_part_meshes` sets
`mesh = null` on a batched body's six part MeshInstance3Ds, which is what the engine's render
instance actually hangs off, and leaves every node, its transform and the arm a torch hangs under
untouched. Measured in both orders on the same crowd, three windows a run (`-- --session --n=100`):
meshes intact 7.66 and 7.61 ms against meshes freed 6.36 and 6.40 -- **1.2-1.3 ms of the 2.4**, with
the draws falling 340 -> 316, `body_us` unchanged (820-931) and `goblin_us` unchanged (1150-1230),
so the saving is outside the pass and outside the bodies. Half, not most: the rest of the rig's cost
survives with no mesh at all, so it is the nodes -- and that half needs the pose to write a per-slot
transform array the draw reads back, with the hands and the torch on a slot-owned anchor, before the
nodes can go. The freed meshes are the DEFAULT (`FARLANDS_BATCH_MESH=0` is the meshes-kept arm).
A live F3 A/B agrees in direction -- 2.85 ms against 3.60 with the switch on, GPU time flat at
1.03/1.08 -- but that pair had 25 and 46 bodies awake, so most of its 0.75 ms is the sleep state
rather than the meshes; the 1.2-1.3 ms above is the one measured on the same crowd in both orders,
and `docs/probes.md`'s session probe is how to repeat it. `probe_goblin_drawcalls` pins itself to
the meshes-kept arm because what it inspects -- each part's mesh, its surfaces, its AABB, one body's
render-object count -- is the rig that only exists with the meshes kept; the freed mode's drawn
crowd is the session probe's `body_us` and its draw count against an empty world's 310.

The ladder's `nan(...)` column is what turned up the bug, and it is why the column exists: from the
`tick` rung up the run printed thousands of `The end quaternion (nan, nan, nan, nan) must be
normalized` from `Bodies.crowd_frame`, which put the console write inside every `process_ms` above
the mesh row. Instrumenting the frame showed the neck's own `step_q` already NaN, its `want` a valid
unit quaternion a hair away from it, and the gap between them `-nan(ind)`. The cause is godot-cpp's
`Quaternion::angle_to`: `acos(d * d * 2 - 1)` with NO clamp on the argument (its comment says acos
does the clamping, and acos answers NaN for an argument past 1 rather than clamping it). Two unit
quaternions a hair apart -- a head that has ARRIVED at its target, which is the steady state of
every glancing body -- round that argument to just above 1. The neck then took `step / gap` with a
NaN gap, wrote NaN into its own step, and every frame after printed the batch's NaN part quaternion.

The fix is `quaternion_gap` in `body_pose_internal.hpp`: `2 acos(|d|)` on a clamped dot, the same
angle without the cancellation and with no out-of-range argument. Before: 7,093 of those errors in
one 12-block/60-block run. After: 0, and the ladder table above is that run. Nothing was guarded
downstream and no gameplay number changed -- the neck is the only caller, and a head that has
arrived is supposed to sit still.

### 31. The split, and the latch that kept it dark - done

`Goblins: N us` answers how much, not of what. Item 22's counter now also carries six buckets, and
the F3 screen folds them into ONE `Split:` row under the total (one row each: two rows in one
`PackedStringArray` render empty while a third beside them draws). Two measured pairs, the same
session as the readings below:

```
Split: tick 200 (push 119 / decide 81) / steer 129 / step 170 / rest 537 (poll 395 / hold 39 / drain 27 / gap 76) us
       Goblins: 1036 us (25.3 us x 41 awake)
Split: tick 158 (push  90 / decide  68) / steer  95 / step 144 / rest 466 (poll 312 / hold 40 / drain 33 / gap 81) us
       Goblins:  863 us (20.1 us x 43 awake)
```

The identity is exact and it is the point of the row: `tick + steer + step + rest` IS the `Goblins`
total, and `poll + hold + drain + gap` IS `rest` (1036 = 200+129+170+537, and 537 =
395+39+27+76). `tick` is the 20 Hz decision layer, itself `push` (the crowd's shared per-tick work)
plus `decide`; `rest` is what every body pays every frame whether it thinks or not -- the crowd
poll, the sleep test, a parked body's held frame, the damage drain -- with `gap` the part of `rest`
the buckets did not claim, so a subtotal cannot disagree with its parent silently. A parked body
pays only `rest`, which is why a crowd with most of itself asleep still reports a total. One live
session, 100 goblins, 41-47 awake, the crowd's own row at 6.0 us a body: `Frame` 2.56-2.66 ms,
`Crowd` 0.53-0.64 ms, `Physics` 0.958 ms, `Goblins` 863-1090 us (20-33 us an awake body).

The trap cost a session and looked like a UI fault from every angle. `MobCrowd` publishes a
window: `poll_tick` rolls the sums into `profile_usec` when `_profile_frame >= 0 and frame !=
_profile_frame`, and the ONLY line that ever wrote `_profile_frame` sat inside that same branch. It
starts at -1, so the branch could never be entered -- a latch that cannot open. The sums were never
published, the row read `Goblins: -` (later `warming up`) for the entire life of every session,
while the bodies were reporting correctly the whole time. Opening the window explicitly on the
first frame (`if _profile_frame < 0: _profile_frame = frame`) is the whole fix: a counter whose
only writer is inside the branch that reads it needs its initial state handled on another path.
The panel showing a plausible `-` beside rows that were correct is what made it read as the
screen's fault, so it is recorded here rather than in the UI notes alone. Also fixed on the way:
`profiling` was only thrown by the F3 key press, so a screen opened before the world (and crowd)
existed never switched it on; `_ensure_profiling()` is now asserted from both `set_open` and
`_refresh`.

### 32. What every body pays per frame, and the read that was paid twice - done

Item 31's row says where the crowd's time goes in a live session: of `Goblins: 1036 us`, `rest` is
537 and `poll` is 395 of that `rest` -- the per-frame floor, paid whether a body thinks or not. So
the floor is what to attack, and `poll` is a crowd-poll call plus `_sleep_frame`: a distance, a
cutoff read and a ground probe. Two of those were avoidable, and one is not what it looks like.

**`_sleep_awake_distance()` was called twice a frame per body.** `_sleep_frame` read the crowd's
cutoff to decide `_sleep_far` and `_sleep_parked` read it again for the line. It is a script
property read (`_crowd.get("sleep_cutoff")`), so that is a String key into a GDScript object -- and
with a String literal it also pays a String-to-StringName conversion on every call. One call a
frame now, passed into `_sleep_parked(distance, line)`, and the key is a `const SLEEP_CUTOFF_KEY :=
&"sleep_cutoff"`.

The probe's `--tiers` line now prints `poll_us` (the same `profile_poll_usec` counter the F3 row
shows, averaged over the window), which is a far steadier instrument than `goblin_us` for this:
three runs an arm, `--n=100`, 98 bodies spawned, 78-83 parked in both arms:

```
              poll_us                       goblin_us
window  before  188 / 196 / 194   after  138 / 148 / 142    -27%
frozen  before  140 / 152 / 148   after  106 / 109 /  99    -28%
```

`goblin_us` fell further (656 -> 526 window, 619 -> 466 frozen) but the later arm also ran on a
faster machine (`physics_ms` 1.46 -> 1.02 in the same runs), so the honest claim is the bucket:
**27-28% off `poll`**, the read removed by construction, with the total's magnitude unconfirmed.
An interleaved A/B was attempted to settle that and the probe hung rather than finishing; it is not
counted here.

**The throttled test was measured and rejected.** Running the sleep test at `SLEEP_CHECK_EVERY`
(0.1 s) for awake bodies instead of every frame cut `poll` the same ~29% (194 -> 138) and saved
nothing at all on the frame: parking is granted through `_sleep_wake_slot()` *inside* `_sleep_frame`,
so a body that asks six times less often parks six times slower -- 83 parked became 71 in the same
window, and the twelve extra awake bodies spent the saving on their steering and step. The lesson is
the one this plan keeps relearning: the per-frame test is not the cost, the *test itself* was, and
throttling moved work into a different column instead of removing it.

### 33. The render clock, and what a body's `_process` costs - done

Item 31's rows are on two clocks and the plan had been reading them as one. `project.godot` sets no
`physics_ticks_per_second`, so physics is 60 Hz, and vsync is off: `Goblins` and its `Split` are per
PHYSICS frame, so at 390 fps that `1036 us` is paid on one frame in six and averages ~0.15 ms.
`Crowd time` is per RENDER frame (`BodyBatch::_process`, its `Bodies::crowd_frame` and
`Bodies.draw_crowd`), and so is every body's own `_process` -- the position lerp and `_turn`'s
`pow`, `lerp_angle` and `rotation.y` write -- for every drawn body, the parked ones included: their
pose is held and their two ends are equal, but the lerp and the turn still run.

`MobCrowd` carries that second clock now, in `BodyBatch.get_crowd_clock`'s shape: cumulative
microseconds and the render frames they covered, fed by `note_process` from each body's
`_process` while `profiling` is on (it is off otherwise, and then nothing is timed). F3 draws it as
`Process time: %.3f ms (%.1f us x %d bodies)`, one row under `Crowd time`, and the probe's `--tiers`
line prints the same counter as `process_us` -- the two read one clock so they cannot disagree.

98 bodies, two runs, per RENDER frame:

```
window  136 / 132 us     frozen  138 / 131 us
```

That is ~1.4 us a body, and 0.13 ms of a 7.3 ms frame at the probe's ~137 fps. So the answer the
bucket was added for is no: the bodies' `_process` is not where a frame's missing 0.6 ms is. The
batch's own pose-and-draw row is four times its size (0.53-0.64 ms), and the turn is ~1 us a body
rather than the ~6 that a frame's whole remainder would imply. The thing to price next is therefore
inside `draw_crowd`, not the turn.

Caveat, and the same one the physics split carries: this is measured with profiling ON, so each body
pays two `Time.get_ticks_usec` reads, a `get_process_frames` and the `note_process` call that the
number does not include (~0.2 us a body per read). A profiling-off reading is the only one to quote
for a total.

### 34. The lights row, and where it actually was - measured

With the render clock in place the next biggest unattributed row was the light gather (now the native `MobLights`), and it
took four attempts to get it down. Every step below is an F3 `Lights time` reading at a hundred
bodies in the live game, in this order:

```
0.223  as it was: every body, both hands, `node.get` on a String field
0.190  StringName fields, the gather inlined, the frustum fetched once a frame instead of
       seven `is_position_in_frustum` calls per carrier
0.096  a carrier list, rescanned at 10 Hz, so the loop walks the ~25 bodies that can emit
0.097  ids cached at rescan time, a body-first rejection before `call(at_method)`, the camera
       position hoisted
0.016  the gather and its push throttled to 120 Hz
0.018  a later window at 582 fps, with the frustum count published: 25/25 carriers passed,
       ~90 us a run, ~3.5 us a carrier -- so the throttle ran the pass less often, it did not
       make it cheaper
```

Three things that were guessed wrong and are worth keeping:

- **The frustum rebuild was not the cost.** Seven `is_position_in_frustum` calls per carrier (each
  rebuilding the projection's planes) were replaced with one `get_frustum()` and a sphere test, and
  the row moved 0.033 ms. The per-body loop was the cost, and the 10 Hz carrier list took 0.094 ms off
  on its own -- but that list replaced more than the loop's length: two field reads a body, an
  `is_instance_valid`, and the loop overhead all went with it. Which of those the 0.094 ms was made
  of is not separable from this measurement, so the item says "the per-body loop" and stops there.
- **The push was not the cost either.** `set_entity_lights` rebuilds two padded arrays and writes
  eight uniforms across the terrain and the water material, which looked like the obvious suspect
  once the loop had been optimised. The row was split into gather and push (`Lights time: 0.097 ms
  (push 0.000)`), and the push measured free. Its eight `set_shader_parameter` literals were still
  converted to function-local `StringName` statics -- a real conversion removed -- but it was not
  what the row was made of.
- **The throttle was a blunt tool that worked.** Unlike the sleep test in item 32, nothing downstream
  depends on how often this runs, only on the set it produces, so 120 Hz costs latency and not a
  different result: a torch moves about 3 cm in 8 ms. It took the row from 0.097 to 0.016, but it
  did it to a cost that was in the per-carrier path and would have been better removed than
  resampled.

**The trap this row has that none of the others do: it is not a count of what is on screen, and the
first reading of it said it was -- which the published count then refuted.** The sessions that crossed
500 fps were all looking at the SKY, and the guess at the time was that the crowd sat below the frame,
so every carrier was rejected and the row measured an empty set. The count now published with the row
says otherwise: `Lights time: 0.018 ms (push 0.000, 25/25 light spheres in frustum)` -- **every carrier
passed**, so the gather ran its full path on all twenty-five in the sky readings too. The test is a
nine-block sphere round the carrier's FEET, and a crowd sitting just below the frame is inside it; a
pass means "this light can reach the view", not "this goblin is visible".

The arithmetic agrees with that: at 120 Hz over 582 fps the pass runs one frame in 4.85, and
`0.097 * 120 / 582` is 0.020 against the 0.018 measured, so a run is still about 90 us -- 3.5 us a
carrier. The throttle changed how OFTEN the pass runs and nothing about what a run costs. The 0.016
and 0.018 readings stand as readings of the gather; they were never readings of an empty frame.

What the sky view does still hide is elsewhere, and is unmeasured:

- **The bodies' draw.** A MultiMesh is drawn or culled as one set, so `GPU time` and the cost of
  drawing the crowd need the camera on it. Nothing in this item covers that.
- **A push that fires.** `push 0.000` means the nearest four lights did not change in the window. It
  is bounded by the throttle rather than measured -- a 50 us push at 120 Hz averages about 0.01 ms a
  render frame at 582 fps -- but no window has yet had awake torch-carriers inside the top four.

**Native port (2026-12-01).** The gather is now `MobLights`, split between
`src/godot_bindings/mob_lights.cpp` (bindings, ready, the 120 Hz gate) and
`src/godot_bindings/mob_lights_gather.cpp` (the carrier cache, frustum test, nearest four and
push). A paired probe on 100 goblins with exactly 25 torch carriers measured the GDScript gather at
**74.97-79.04 us** and its `_process` at **65.68-70.18 us**; native `MobLights` reads **24.49-24.84 us** and
**32.00-32.55 us**, **3.0-3.2x** and **2.0-2.2x**, with the same camera and bodies. An earlier run that did not
clear the spawn's random offhand roll had 49 carriers and gave the same ratio (118.30 / 97.85 vs
39.10 / 46.41, 3.0x / 2.1x). A 600-step paired run covers the initial set, a body added after the
first rebuild, a late main-hand carrier, a body removed from the tree, the emptied set (exactly
one empty push, then no push) and the restored
set; every `_last_positions`, `_last_ids`, `frustum_pass`, `frustum_seen` and `_pushed` value
matched. `probes/probe_mob_lights.gd` keeps the checks and prices the native node on the same
crowd; its own post-checks reading across runs was 25.6-38.0 us gather and
34.0-42.1 us process, so the paired A/B is the speedup and the probe reading is a sanity check.
The port also removed two per-carrier costs the script paid: `has_method` is skipped for a
native `Goblin` (the methods are bound), and the nearest four are shifted in fixed arrays instead
of through three `Packed*::insert` engine calls per candidate light.
- **`Process time` is not affected at all.** `_process` runs for every drawn body whatever the camera
  sees, so its 0.041 ms does not depend on where the camera points.
- **`Crowd time` is expected not to be.** `crowd_frame` and `draw_crowd` cull nothing; only the GPU
  half of the draw is culled. The row read 0.353-0.411 ms across windows at a similar `Asleep`, which
  is about +-0.03 of noise, and reading it both ways is the check still owed.

Same period, same campaign, the other row that moved: a parked body now drops `_process` once its turn
has settled (`TURN_SETTLED`), because a held pose with equal interpolation ends has nothing to draw.
`Process time` 0.134 -> 0.038 ms in game, and the probe's own render-frame clock `process_us`
125/126 -> 29/23 us a frame. That row does not care where the camera points.

**Every number in this item was taken looking up at the sky, and the camera-on-crowd readings are
PENDING.** Two readings are owed and neither has been taken: three `Frame` windows at a hundred
bodies with the camera on the crowd (the GPU and draw cost the sky view hides), and three at
`Mobs: 0` in the same spot, `Asleep` logged with each. Until they are, this item records how the row
came down, not what a player's frame costs.

**The monitors are unusable for any of this.** `--session` now prints wall-clock frame time because
`TIME_PROCESS` and `TIME_PHYSICS_PROCESS` do not merely over-report: one run printed `process_ms=1805`
and `physics_ms=247` against a wall mean of 13.65 ms, and the same mode hit a 23-second frame. A
delta between two states is taken from wall clock or from a row's own clock, never from a monitor.

### 35. The sleep policy, native - on by default

The per-body sleep policy is the largest bucket a crowd's physics frame carries, and it is the same
twenty comparisons a hundred times: a distance to the player, the crowd's cutoff, an on-ground test,
a damage drain and (parked) a support probe. It is now `src/engine/sleep_policy.cpp` -- a pure
function over a flat slot array, pinned by `tests/test_mob_sleep.cpp` -- run for the whole crowd in
ONE call a frame by `MobSleep` (`src/godot_bindings/mob_sleep.*`), from `MobCrowd._physics_process`
at priority -1000 so it is before any body. A body that parks turns its own physics off
(`set_physics_process(false)`), so a parked body costs nothing in script at all. `MobCrowd.native_sleep`
is on; `false` is the old path, kept whole, so the two can be alternated in one session.

Measured, `probe_goblin_swarm -- --tiers --n=100` on the same crowd:

```
                    goblin_us   per_awake_us   poll_us   physics_ms   sleep_us_frame
old (per body)      488 / 453    30.5 / 30.2   150 / 119   1.05 / 0.96      --
native              179 / 141     8.9 / 14.1      0 / 0    0.61 / 0.51    4.2 / 4.0
```

That is -63% / -69% of the crowd's physics frame with the asleep trajectory unchanged (81/85
average against 81/83) and `parked_speed=0.00`, and the whole policy for a hundred bodies costs
about 4 us a render frame instead of a bucket per body. The F3 `Split` loses `poll` and `hold`
entirely on this path -- they are inside the sleep pass now -- and gains `Sleep time`, which is
`MobCrowd.sleep_usec` over the physics frames between two readings.

Three behaviours are ported as they BEHAVE rather than as they are documented, so the A/B above is
like for like: `SLEEP_IDLE_BEFORE_PARK` is inert (the branch returns the same hold the next branch
does, so a still body parks on its first still frame); `seconds` accumulates once per full check, so
a far parked body's "20 s" glimpse is about two minutes of real time; and with no player nothing
parks, which is what the comment always said and the code did not.

Still owed: the wake-latency probe reads `crossed=0` on BOTH arms at `--near=4`, so it cannot
discriminate and the 71 us / 131 ms figure is not comparable; and a hit wake, an alert wake and a
die-while-parked spawn into the reused slot are unwritten. The earlier `--support` FAIL
(`parked=91/98`) was the probe's terrain: the recorded `--n=98` pair read `parked=97/97` and
`woke=97` (native `reparked=96`, script `93`); later native spawns read 87/87 and 70/70, and at
`--n=12` both read `12/12`. The spawn count varies with the ground; the invariant is parked == woke.

### 36. The crowd node, native

Why this file: the four named candidates were unavailable when the port resumed -- the goblin, viewmodel and dropped-items scripts are already native, and the player-model script is
one body at 14.50/16.12 us, whose rig contract is now repaired and whose probes are green, but
whose 2,412 lines, goblin inheritance and path-attached scenes did not justify a port for that
saving at the time. The player model has since been ported as the native `PlayerModel`, with the
GDScript wrapper removed and the body scene rooted at the native class; this item records why the
crowd node was taken first. The next largest self-contained per-frame script
with an existing probe was the 489-line crowd node.

The crowd script did five jobs a frame for every body: it solved the registered bodies'
mutual push on the 20 Hz solve accumulator, ranked the awake cutoff every twelfth physics frame,
resolved the player's look and the dropped-item census once for the whole crowd, handed out eight
wake slots a frame, and dispatched `MobSleep` from `_physics_process` at priority -1000. All five
are now `src/godot_bindings/mob_crowd.cpp` (bindings, lifecycle, registration, sleep dispatch,
poll), `mob_crowd_solve.cpp` (push/solve) and `mob_crowd.hpp`; the script is deleted.

Nothing outside the file changed. `MobCrowd` keeps its class name, its `register`/`unregister`,
`push_tick`/`poll_tick`, `note_asleep`/`note_profile`/`note_process`, `take_wake_slot`,
`configure_sleep`/`set_sleep_busy`/`wake_sleep` calls, its `native_sleep`, `push_disabled`,
`profiling`, `asleep_count`, `solve_usec`, `push_solves`, `sleep_usec`, `sleep_runs`,
`process_usec`, `process_frames`, `profile_usec`, `profile_tick_usec`, `profile_steer_usec`,
`profile_step_usec`, `profile_push_usec`, `profile_poll_usec`, `profile_hold_usec`,
`profile_drain_usec`, `sleep_cutoff`, `poll_player`, `poll_items`, `poll_eyes`, `_parked` properties, and its
`_physics_process` priority. `Main.tscn` carries `type="MobCrowd"`. (`solve_us_ps`, `solve_us_frame`
and `push_hz` are computed by the swarm probe from `solve_usec`/`push_solves`, not node fields.)

The port is like for like: the solve still calls the same `Bodies.push_pairs`, builds the same
positions/sizes arrays in registration order, appends the player only when the scene has a
`current_scene` with a `push` method, skips parked bodies by identity, and re-ranks the cutoff
with the same 24th-smallest distance. The only representation change is bookkeeping: `Ref<MobBody>`
lets the node drop a freed body instead of holding a dangling Variant, and the parked/sleep maps
are keyed by pointer rather than by object; no live-body behavior changed. The sleep policy's own
numbers, order and hold rules are unchanged; only its caller moved into C++.

Paired on the same settled world, `probe_goblin_swarm -- --tiers --n=98 --at=12 --tier-wait=6`
(97 bodies alive on both arms):

```
                 solve_us_frame   solve_us_ps   sleep_us_frame   physics_ms   push_hz
script                  5.8          1,519            1.5           0.60        20.0
native                  1.7            455            0.9           0.58        20.0
native repeats          1.7-1.9        441-476        0.9-1.0         0.58-0.67    20.0
```

That is **3.0-3.4x** on the solve and **1.7x** on the sleep dispatch; `physics_ms` is 0.60-0.67, i.e.
no stable win, and the solve/sleep buckets are the claim. Same 20 Hz cadence,
the same `parked=0/asleep=0` tier state and the same parked/woken counts on both arms (97/97 in
the recorded pair; later spawns gave 87/87 and 70/70, and the post-wake trajectories vary:
reparked 93-96 native / 93 script, `after` 0.29-0.50 / 0.29 s). The tier
probe's own columns (`goblin_us`, `per_awake_us`, `poll_us`, `tick_us`) are unchanged within their
run-to-run spread, which is the check that the node did not move work into the bodies.

`probes/probe_mob_crowd.gd` is the wiring check that stays after the script: ten bodies in a
grid, the exact `Bodies.push_pairs` deltas in registration order, a parked body skipped while its
neighbours still move, an unregistered body left still, a parked body re-registered without a wake
report staying parked (and readable through `_parked`), eight wake slots on one physics frame and
a reset on the next, and the shared poll resolving a scene `Player`/eye/root `DroppedItems` with
the player appended last and pushed once. `probe_mob_push.gd` still passes on the real player and
goblin bodies.

**Review.** The C++ was read against the script before it was optimised, on the five axes that
have broken ports here before: **ordering** (registration order, player last, `slot * 4 + kind`,
poll before policy, cutoff before solve), **rounding** (`roundi` -> `llround` on a positive
60 x 0.05, `maxf`/`minf` -> `std::min`/`std::max`), **float widths** (float distances, float wake
windows, float event hurts, cutoff stored as double), **tick vs frame** (solve accumulator and the
physics-frame last guard, poll and wake slots on `get_physics_frames`, `note_process` on
`get_process_frames`, profile publish on the poll frame), and **early returns** (empty/disabled/
accumulator/frame in `push_tick`, empty solve, duplicate registration, unregister slots, poll and
cutoff frame guards, null-owner events). There are no signals on this node; the three node calls
are dispatched in event order with the script's `is_inside_tree` skip. The only bookkeeping
difference is that the parked map owns its `Ref<MobBody>`, so a parked body cannot be freed and
have its address reused, and `prune_bodies` drops only an invalid Ref rather than every key absent
from `bodies_`. `unregister` deliberately leaves the parked key alone, so a re-registered body
stays parked exactly as the script's dictionary did. No live-body difference was found.

## The behaviour framework, before the mobs

The goblin's behaviour was native but goblin-shaped: `disposition` was one branch, the pack shout was
a call to `alert_nearby`, and there was nothing to give a second mob without copying the first. The
framework that came out of it is [mob-behavior.md](mob-behavior.md): orthogonal axes in
`data/behaviors.json`, one pure `decide` for every body, and a transactional load of the pair. The
goblin is unchanged by it, which `probe_mob_behavior_trace.gd` and the six probes it already had are
the proof of; the one deliberate difference is that a body that recovers above its flee threshold now
stops running, because the old flag was set and never cleared.

What that buys is the thing this plan was waiting for: a zombie, a wolf, a deer, a guard and a bat are
five entries in a data file, and only their **bodies** are left. The remaining work is the one listed
at the end of [mob-behavior.md](mob-behavior.md#what-remains-before-final-mobs): a node, a model,
drops and a spawn rule per mob, the `flying`/`swimming` movement policies, and the hunger and taming
needs that are still two flags.
