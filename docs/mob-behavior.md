# Mob behaviour: axes, not an enum

A mob is not a name in a list. It is a combination of **orthogonal axes** — what it thinks of other
bodies, how it moves, how it moves with others, what it answers a hit with, where it belongs, what it
does with its idle time, and what its needs are. A wolf is conditional-hostile, in a pack,
retaliatory and a run-away; a zombie is hostile and nothing else; a deer is passive, in a herd, and
runs when struck. Each of those is a value of an axis, shared with mobs it has nothing else in common
with, and the second mob is a new combination rather than a new class.

The engine implements the **policies**; `data/behaviors.json` selects and parameterizes them. The
per-frame decision is one function, `VoxelEngine::BehaviorPolicy::decide(profile, state)`, which is
pure: no world, no scene, no RNG and no branch on a mob's name. That is what lets it run in the test
binary, in a probe with a stub body, and in a body in a world, and answer the same thing in all
three — and it is why the hot path has no per-mob `if` chain.

Acquisition is the one thing `decide` cannot answer, because it asks the world a question: a
`hunts` body looks for the player it can see (`Goblin::hunt_player`, once every ten ticks so a
crowd does not raycast every one) and only then decides. `decide` never picks a target; it
answers what a body with one may do.

`decide` answers the whole decision; the three ambient verbs — a stroll, a loot errand and a shout —
also have a smaller answer, `BehaviorPolicy::idle(profile)`: three bools. That is all a body's idle
clock needs and all it reads between fights (`_advance_ticks` for the stroll and the pile,
`alert_nearby` for the shout), and `decide` starts from the same call, so the rule has one owner.
A `static_assert` holds the answer to three flags: an idle tick pays for three bools, not for the
eleven fields it does not read.

```
src/core/mob_behavior.hpp            the axes, the profile, the state, the decision, the registry
src/core/mob_behavior_internal.hpp   the field tables five translation units share
src/core/mob_behavior_parse.cpp      the document reader
src/core/mob_behavior_fields.cpp     the one field dispatcher (profile members and dotted overrides)
src/core/mob_behavior_bindings.cpp   a mob's `behavior`: which profile it runs, read from mobs.json
src/core/mob_behavior_validate.cpp   the ranges that make a profile a body, and the built-in set
src/core/mob_behavior_load.cpp       the registries and the all-or-nothing pair load
src/core/mob_behavior_policy.cpp     `decide`
src/godot_bindings/goblin_behavior.cpp  the body's profile, its state, its decision, its territory
src/godot_bindings/mob_behaviors.cpp     the `MobBehaviors` binding: load, names, profiles, decide
```

## The axes

| Axis | Values | What it decides |
|---|---|---|
| `disposition` | `passive`, `neutral`, `conditional_hostile`, `hostile` | Whether the body may take a target at all: never; only once it has one or was provoked (and only if it retaliates); unless a needs flag suppresses it; always |
| `movement` | `ground`, `flying`, `swimming`, `stationary` | `moves()`, read where the wish is made: a `stationary` body decides like any other and `_steer` returns before it makes one, so it never takes a step, while `flying` and `swimming` still move -- they are the axis the next mobs need, and the ground rules are what is not applied to them yet |
| `group` | `solo`, `pack`, `herd`, `swarm` | Whether a shout has anyone to reach: `call_for_help` on a solo body is inert |
| `activity` | `ambient`, `pursuer`, `looter` — a **mask**, one name or a list | `lingers()` (strolls and glances), `pursues()` (the fight), `loots()` (the pile scan) |
| `territory` | `none`, `home_radius`, `guard_post` | Whether being far from `home` wins over fighting: the body walks back and drops what it was chasing |
| `retaliate` | bool | A neutral body answers a hit; a passive one does not, whatever this says. Accepted nested as `reactions.retaliate` too, which is the spelling the goblin's own profile uses |
| `hunts` | bool | Gives the body a target instead of waiting for one: the player it can see, inside `aggro_range`, taken without a hit. The acquisition half of a fight, refused on a passive or neutral body; the goblin does not hunt (it waits to be hit), the zombie does |
| `reactions.flee` | `{enabled, health \| health_fraction, distance, radius}` | Below the threshold the body runs from what hit it; past `distance` the fight ends |
| `reactions.call_for_help` | bool | A hit shouts for the pack (`group` must not be solo) |
| `feeding.hostility_suppressed_by` | `fed`, `tamed` | Conditional hostility ends when one of these is set |
| `feeding.tame` | bool | May be tamed — a feeding rule, not a fight one |

The numbers a fight reads are axes too, because a profile is a *body*: `reach`, `reach_slack`,
`stop_distance`, `close_gap`, `press_rise`, `aggro_range`, `leash`, `call_radius`, `home_radius`,
`guard_radius`. Every one defaults to **the goblin's own constant** in `goblin_config.hpp`, so a
profile that states only `"disposition": "conditional_hostile"` is a wolf-shaped goblin rather than a
mob with no numbers — and `tests/test_mob_behavior.cpp` holds the two sets in step.

Two of them are stated as `0` to mean "the body's own": `leash` 0 is its `follow_range`, and
`call_radius` 0 is its `alert_box`, both from `data/mobs.json`.

## The decision order

`decide` is the whole contract, and the order is the contract's most important part:

1. **Territory.** Outside its own radius a body goes home, whatever its disposition, and the target
   it had is not followed out of its place.
2. **The run-away.** Below its threshold it runs — and it needs **no target**: a passive body that
   was hit runs from where the hit came, which is the one rule a body with no anger to spend has. A
   body whose needs are met does not run from the body that met them (a fed wolf does not flee the
   feeder), and past `flee_distance` the fight ends rather than running forever.
3. **Disposition.** A body that may not take a target drops the one it has — that is what feeding a
   wolf *ends* a chase instead of starting a quiet one. A body with no target is idle.
4. **What ends a fight.** The target's death, an anger window that ran out, and the distance past
   the leash. (A fourth end lives in the body and not here: the chase's patience clock,
   `kChaseWaitTicks`, gives up on a route the planner will not produce. `decide` never sees a route,
   so it cannot own that one.)
5. **The reach**, with its slack on the way out only, so a body hovering on the boundary does not
   drop and re-plan its route every tick.
6. **The press.** With no route in hand, a target in sight and close, and no step up, the last pace
   is walked straight at it — and in liquid, always.

Everything the decision needs is in the state the caller passes: `sees`, `wet`, `has_route`, `gap`,
`away`, `dy`, `home_distance`, `anger_ticks`, `provoked`, and the two need flags. The body fills it
from the world (`Goblin::behavior_state`), so the policy never asks a question of the world itself.

## The file

`data/behaviors.json` holds shared **profiles** and the **mobs** that run them. A mob that states
nothing but a profile name costs one string pair; a mob that states its own changes gets a resolved
copy of its own, named after itself, so `profile("wolf_pack")` still answers the shared one and
`for_mob("wolf")` answers the whole thing that body runs. A mob that states no `behavior` at all
runs the profile named after it, then the built-in set — which is the goblin. The loader warns,
naming the body, for every mob that ends on the built-in goblin, because that is the right answer
for a build with no behaviours file and a forgotten key everywhere else.

The binding is the **mob's**, so it lives in the body's own entry in `data/mobs.json`, beside its
health and speed; `data/behaviors.json` is the library of profiles and names no mob:

```json
// data/behaviors.json -- what a body can do
{
  "profiles": {
    "wolf_pack": {
      "disposition": "conditional_hostile", "group": "pack", "reach": 1.6,
      "feeding": { "hostility_suppressed_by": ["fed", "tamed"], "tame": true },
      "reactions": { "retaliate": true, "flee": { "enabled": true, "health_fraction": 0.2 } }
    }
  }
}

// data/mobs.json -- what a body is, and which of them it runs
{
  "mobs": {
    "wolf": { "behavior": { "profile": "wolf_pack", "aggro_range": 24 }, "health": 20 }
  }
}
```

`{"profile": "wolf_pack"}` with nothing else is the long spelling of `"wolf_pack"`: it binds the
shared profile rather than making a copy of it.

A `mobs` map left in `behaviors.json` is refused with a message pointing at `mobs.json` rather than
ignored, because a silent no-op is a file whose author believes it assigns behaviour. A misspelt
key in a mob's entry (`"behaviour"`) is refused for the same reason: it would otherwise leave the
body on the built-in goblin and load green.

`disposition` is the only required field. A `_comment` key is ignored wherever it appears. The two
thresholds are one question with two spellings — half-hearts (`health`) or a share of the body's own
bar (`health_fraction`) — and a file that states both is refused rather than one silently winning.
The run-away's three numbers live in `reactions.flee` and nowhere else, so a threshold has one
spelling.

The field tables are in [data-schemas.md](data-schemas.md#data-behaviorsjson).

## All or nothing

`load_mob_config(mobs_text, behaviors_text, error)` is the only way in, and it stages both files
before it commits either:

1. `parse_mobs_json` stages the attributes;
2. `parse_behaviors_json` stages the profiles and validates every one of them;
3. every mob's `behavior` is resolved against the *staged* profiles — a name the behaviours file
   does not define is a reference to nothing, and only the pair can see it — and a mob that states
   its own changes gets a resolved copy. (The mobs document is read twice, once for the attributes and
   once for the assignments: two readers, two cores, neither needing the other's fields.);
4. two vector assignments commit both.

Any failure stops before step 4 and leaves the previous configuration exactly as it was — there is no
window in which a body sees one file's numbers beside the other file's absence, and no half-updated
crowd. The error names the file, the profile or mob and the field:

```
profile "wolf_pack": "reach" must be above zero
profile "wolf_pack": reactions: "health" and "health_fraction" are one threshold
mob "ghost": "behavior": "nothing" is not a profile data/behaviors.json defines
mob "ghost": "behavior" needs a "profile" name
mob "ghost": "behaviour" is not a mob field
behaviors.json: "mobs" moved to data/mobs.json -- each mob states its own "behavior" there
behaviors.json is not JSON: json: duplicate key at offset 41
```

`probes/probe_mob_behaviors.gd` feeds the live registry a malformed document, an unresolved profile,
a bad range, an unknown disposition, a duplicate key, a document with no profiles, a leftover `mobs`
map and five bad `behavior` entries (an unresolved profile, a missing `profile`, an override path that
is not a field, a misspelt key and the old `overrides` shape), and reads the goblin's profile back
after every one of them. It then loads a body nothing gives a profile and reads `unprofiled_names()`
for it, so the pair's one warning is proven to fire rather than assumed.

## Goblin equivalence

The goblin is the baseline. `probes/probe_mob_behavior_trace.gd` runs the real `Goblin` on a stub
world through eight fixed states with the planner held (so no RNG is spent) and prints the decision
each one left behind; the six probes the goblin already had are the other half of the proof. All of
them pass on the same lines they recorded before the framework existed:

| Probe | What it holds |
|---|---|
| `probe_mob_behavior_trace.gd` | pursue / fight / leash / flee / above-threshold / healed / fed wolf / passive hit / dead target / guard post / movement: `state`, `fleeing`, `reach`, `closing`, and whether a target is still held |
| `probe_mob_behavior_policy.gd` | the six behaviour cases, through the binding, from the shipped profiles |
| `probe_mob_behavior_swarm.gd` | the mixed-crowd matrix (below) |
| `probe_mob_behaviors.gd` | the pair load, the overrides, and the rollback |
| `probe_goblin_fight.gd`, `probe_goblin_flee.gd`, `probe_goblin_loot.gd` | the goblin's own fight, run-away and loot, unchanged |
| `probe_mob_push.gd`, `probe_mob_crowd.gd`, `probe_mob_attributes.gd` | crowd push, crowd policy, and the shipped attributes |

**Deliberate differences**, each a documented decision rather than a side effect:

- **A recovered body stops running.** The old branch set the fleeing flag and nothing ever cleared
  it, so a healed goblin ran for the rest of its life. The policy re-reads the threshold every tick
  and the body clears `fleeing_` on the first tick it is above it. Pinned on the BODY by the trace's
  `healed` case (one body, 2 half-hearts then 6, two ticks) and on the policy by
  `tests/test_mob_behavior_policy.cpp`'s re-entry case.
- **A hit is remembered without a target.** `provoked` + the hit's position are what a passive body
  runs from; the goblin always takes the puncher (it is hostile, and inside its `aggro_range` does
  not matter to it), so this is unreachable for the goblin and is the deer's rule. It is cleared by
  `_give_up`, the same place the target is dropped.
- **Going home comes before giving up.** A guard out of its radius walks back and drops the target on
  arrival; dropping it on the tick it steps out would leave it standing outside its post.
- **`fed`/`tamed` are inert for the goblin** — its profile has no `suppressed_by`, so the flags it
  carries are never read as a reason to stop.

## The shipped profiles

| Profile | What it is |
|---|---|
| `goblin_pack` | The goblin, exactly as it was: hostile, ground, pack, ambient + pursuer + looter, retaliatory, shouts, runs below four half-hearts |
| `zombie_pursuer` | Hostile and a pursuer only: never strolls, never loots, no run-away, solo |
| `wolf_pack` | Conditional hostile in a pack; fed or tamed ends it; runs at a fifth of its bar |
| `deer_herd` | Passive in a herd; never takes a target; a hit is a reason to run (60% of its bar) |
| `guard_post` | Neutral, retaliatory, solo, holds a `guard_post` radius of eight |
| `stone_sentinel` | Neutral, stationary, solo, holds a post: the movement axis's proof -- it decides to press and never moves |
| `bat_swarm` | Passive, flying, swarm, ambient: the movement axis the next mob needs |

Two mobs are bound to a body in `data/mobs.json` — `goblin` and `zombie`, both on the same native
`Goblin` node, which is told which entry it is (`mob_type`). The other five are **profiles a probe
assigns to a real `Goblin`** (`_behavior`), which is what makes the axes provable for mobs whose
models do not exist yet: one native class, one resolved profile per body, no per-mob subclass and
no per-frame dispatch. The zombie is the first proof that the second mob is an entry, a model and
a loot table rather than a copied body (`probes/probe_zombie.gd`).

## What remains before final mobs

- **The bodies.** A wolf, a deer, a guard and a bat each need a node, a model, drops and a spawn
  rule. The behaviour is data; so is a mob's numbers and table — the zombie's own model
  (`src/godot_bindings/zombie_model.cpp`, a surface table and a skin on the goblin's rig) is the shape a
  third one follows. `goblin_model.cpp` is a deliberate visual subclass and is not ported.
- **Movement.** `stationary` is enforced (`_steer` makes no wish for one and retires any plan it
  was handed), but `flying` and `swimming` have no consumer yet: a bat that flies is a caller that
  ignores the ground rules, not a movement policy.
- **Needs.** `hunger` is not an axis yet; `fed` and `tamed` are the two flags a behaviour can read.
  Taming needs an interaction, and hunger needs a clock and a food item.
- **Spawn rules.** Which profile a body gets is data (`mobs.json`'s `behavior`), but *where* bodies appear is still the
  spawn tool's own business.

## Mixed crowds

One probe, `probe_mob_behavior_swarm.gd`, one arm at a time, in the streamed world, all eight arms in
ONE seeded batch on the final build: the same grid of bodies, the same two windows (idle, then the
same crowd in a fight), 170 frames each of 180, the first ten dropped. `body_us` is the crowd's own
cost in one physics frame -- every body that RAN that frame's `tick_us + steer_us + step_us`, summed
(a parked body is skipped, not counted at its last frame's price) -- and the columns beside it are
that cost's own P95 and P99. `ai_us` is one `decide` through the binding; `plans/s` is plans the
planner finished in the window.

| Arm | Bodies | Idle µs (avg / P95 / P99) | Fight µs (avg / P95 / P99) | Fight plans/s | `ai_us` |
|---|---|---|---|---|---|
| baseline | 1 | 11.9 / 23 / 54 | 9.7 / 18 / 25 | 0 | 8.4 |
| goblins | 280 | 556.3 / 871 / 1012 | 552.0 / 842 / 1445 | 0 | 6.8 |
| + zombies | 280 | 552.8 / 835 / 1008 | 528.4 / 746 / 969 | 0 | 6.2 |
| + wolves | 280 | 522.5 / 750 / 902 | 511.6 / 754 / 1058 | 0 | 5.4 |
| three types | 280 | 514.9 / 785 / 885 | 542.6 / 818 / 1547 | 0 | 6.6 |
| four types | 280 | 493.4 / 785 / 880 | 704.3 / 1227 / 1433 | 131 | 4.9 |
| four types | 400 | 897.2 / 1308 / 2514 | 854.7 / 1361 / 1545 | 150 | 5.6 |
| four types | 500 | 986.1 / 1489 / 1722 | 1331.3 / 1857 / 1971 | 154 | 5.9 |

The number that matters is per body, and it does not grow with the number of **types**: 280 bodies of
one profile cost 2.0 µs a body a frame idle and 2.0 in a fight, 280 across four profiles cost 1.8
idle and 2.5 in a fight, and 500 across four cost 2.0 idle and 2.7 in a fight. A second mob is a
profile, not a class, and the crowd does not pay for the difference -- `decide` is 4.9-8.4 µs either
way, because it is the same function with a different struct.

The whole frame is not the crowd, but on an idle machine it is close: the loop is paced at 6.9 ms and
the arms read 6.9 ms average with P95 7.1-9.5 and P99 7.3-9.8 (worst 10.9 ms), while the crowd's own
0.5-1.3 ms is 7-19% of it. `plans/s` is 0 in most fight arms on purpose: the crowd is packed inside
every body's reach, so it presses rather than plans. The arms that do path are the four-profile ones,
where the deer run and the wolves follow them -- 131-154 plans a second at 280-500 bodies, through the
same planner and the same thread pool.

The crowd's sleep dispatch is 14-35 µs a frame and its static-memory delta is 5.1-7.6 KiB idle; the
fight arms' 167-218 KiB is the plans and the loot pile scan.

Two things this table is not. It is not a claim about the drawing path -- nothing is drawn in a
headless run -- and it is not a variance study: run-to-run spread on this box is around 10% (the
four-profile fight arm read 0.64 ms in an earlier single run and 0.70 ms here).

See [probes.md](probes.md) for the probe suite, and [archive/v1-missing.md](archive/v1-missing.md)
for the old Godot swarm probe notes.
