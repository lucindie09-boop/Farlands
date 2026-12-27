# Mob plan

What is left to do on the mobs, in the order it is worth doing. The done half of this plan —
the native body port, the chase and collision fixes, water and heights, loot, the whole sleep
and crowd-cost campaign — is the record in [archive/mob-plan-done.md](archive/mob-plan-done.md);
the behaviour axes themselves are [mob-behavior.md](mob-behavior.md). Item numbers keep their
old values, so "item N" resolves here when open and in the archive when done.

The order is by value, not by size. The first group is things a player would call broken; the
next few need a decision about the game rather than more code; the last group is the structure
that keeps the second mob from costing a week.

## What a player would call broken

### 4. Target lifecycle around death
When the player dies the goblins keep swinging at the body, and their anger survives the
respawn,
so a return can be met by a mob that is already angry across the map. `died` should clear every
goblin's target. Cheap, visible, and the one path a stub-world probe cannot see.

### 5. The fight has no sound and no reaction
No hurt sound, no attack sound, no death sound; no red flush on a hit, no death animation, no
loot. A blow is currently a number going down. This is the highest feel-per-line item left: hurt
flash and death fall are local changes to the mob's model and health, sound needs only the
existing audio path checked.

## Needs a decision, not just code

### 6. A headless roam probe that can run
Every behaviour is proved against a stub world; the one thing never tested is a goblin pathing a
real chase, which is where all four of the last reports came from. A synthetic grid with a
platform, a ledge, a pit and a valley would pin the platform, leash and close-in cases as
regressions.

### 7. Persistence, despawn and a cap
If a spawned mob is only a scene node, a save/load wipes it and the egg is a toy. A
spam-clicked egg is also an unbounded per-tick cost — each chaser raycasts for sight every tick
and plans every few. Persist a spawned mob (position, health, no target) and despawn it past
about 128 blocks.

The cost side is measured (the crowd-cost campaign in the archive): what is still open is the
persist/despawn half, plus the leftovers that campaign named — the engine calls themselves (a
skinned crowd drawn from one buffer with no per-body nodes is a different renderer, not a
cheaper frame), the ~1.9 cores the planner spends on a hundred strolls that all go somewhere
different, `_loot_look`'s `nearest_item` walk over every pile every five ticks, and a per-body
update LOD (full rate near and on screen, reduced out to a second radius, frozen past it),
which needs its own instrument because a probe crowd stands in front of the player.

### 8. Reach against the player's own
The goblin hits at 1.45 blocks three-dimensionally; if the player's own reach is nearer four,
the
mob can only land a blow by walking into range and the fight is decided before it starts.
Pick
both numbers together.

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

### 13. A mob base out of the goblin body
The body now holds health, the hurt window, knockback, anger, chase, flee, gathering and the
planner steering. Every open item above lands in it. Extract after the correctness work, so the
base is cut from behaviour that is already right.

### 14. Guards on the egg
Spawning into a block, on a liquid, in mid-air, or inside the player's own feet; a short use
cooldown so one click is one goblin; whether the egg is consumed. Trivial, and the first thing
anyone tries.

### 15. Measure a pack before optimising it
The swarm probes answered the cost question (see the archive), so what is left is the decision:
if a live crowd still reads expensive, throttle the sight check and share one plan per pack with
offsets.

## Where the rest lives

The behaviour framework — orthogonal axes in `data/behaviors.json`, one pure `decide` for every
body — landed before the mobs it was built for, and its own remaining list is at the end of
[mob-behavior.md](mob-behavior.md#what-remains-before-final-mobs): a node, a model, drops and a
spawn rule per mob, the `flying`/`swimming` movement policies, and the hunger and taming needs
that are still two flags.
