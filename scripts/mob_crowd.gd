extends Node
## The crowd's mutual push, solved once per tick for every registered body.
##
## Bodies are boxes, and two boxes in one place is not something the reference allows: it pushes a
## pair apart on the axis their centres are furthest apart, by at most 0.05 a tick
## (`Entity::push`), and the world's own collision does the rest. The arithmetic is
## `src/engine/entity_push.cpp`, and `tests/test_entity_push.cpp` pins the batch against the
## per-pair form.
##
## WHAT THIS REPLACED is the reason it exists. Each goblin used to do the whole solve itself, once
## a tick: a walk of `get_nodes_in_group("goblin")`, an instance-id comparison per pair and a
## `Bodies.push_pair` call that built a Dictionary — at a hundred goblins that is 10,000 group
## visits and 5,000 native calls per tick, 200,000 and 100,000 per second, from scripts, on the
## main thread. The dropped items' solver already had the answer (`ChunkManager.solve_item_bodies`:
## gather every body into flat arrays, one call per substep), and this is the same shape for mobs.
##
## The player is an entry like any other: `scripts/goblin.gd`'s `_player()`, put LAST in the array,
## so the last delta is theirs and is pushed once instead of once per goblin leaning on them.
##
## ONCE PER PHYSICS FRAME, not once per call. Every registered body ticks on the same frames (they
## all advance on the same delta), so the first one to tick solves the crowd and the rest of that
## frame's calls are no-ops. The frame is the guard rather than the tick number because a body
## spawned later has its own count — two groups with different numbers would each think they were
## first and solve the crowd twice on the same tick.

## The sim's own body box, the same one `goblin.gd` moves and `Bodies` tests.
const BODY := Vector3(0.6, 1.8, 0.6)

## Bodies the sleep policy may wake into a wake window on ONE physics frame. A hundred parked
## bodies whose windows open on the same frame would arrive at that frame together and read as a
## spike; the reference caps it for the same reason (Paper's `wake-up-inactive.max-per-tick: 8`).
const WAKE_SLOTS_PER_FRAME := 8

## Every registered body sim, in registration order (the player is not in here: they are appended
## per solve, so a player who is respawned is simply found again).
var _bodies: Array = []
## The physics frame the crowd was last solved on.
var _last_frame := -1
## How many bodies the sleep policy has parked right now. A counter, because the bodies report
## their own transitions (`note_asleep`) instead of the debug screen walking the group to ask.
var asleep_count := 0
## The frame the wake slots were last handed out on, and how many of them it used.
var _wake_frame := -1
var _wake_used := 0

## The shared per-tick poll, in `push_tick`'s own shape: the first body to reach a physics frame
## resolves what the whole crowd can share ONCE -- the player, the player's eye point and the
## dropped-items node -- and every other body that frame reads it. What it replaces is per BODY per
## tick: `goblin.gd`'s `_player()` (`current_scene.get_node_or_null("Player")`) in its gaze, and
## `_dropped_items()` (`/root/Main/DroppedItems`, four times a second through `_start_loot`).
## Measured on `probes/probe_goblin_swarm.gd`'s `shared poll` arm at 100 and 189 bodies: 6-9% of
## the physics frame, ~1-2 us a body, and nothing a player can see -- each body still measures the
## distance from its OWN feet, which is the part that was never shared. The parked bodies do not
## even ask: their only shared input is where the player is, which they hold.
var poll_player: Node3D = null
var poll_eyes := Vector3.ZERO
var poll_items: Node = null
## The physics frame the poll was last resolved on (-1 is "never").
var _poll_frame := -1


func _ready() -> void:
	_last_frame = -1


## A goblin's `MobBody`. Registration is idempotent: a body that is already here is not added twice.
func register(sim: RefCounted) -> void:
	if sim == null or _bodies.has(sim):
		return
	_bodies.append(sim)


## Called from the goblin's `_exit_tree`: a dead body's sim must not be solved, or pushed, after
## its node is gone.
func unregister(sim: RefCounted) -> void:
	_bodies.erase(sim)


## Resolves the shared poll once per physics frame; every later call this frame returns.
func poll_tick() -> void:
	var frame := Engine.get_physics_frames()
	if frame == _poll_frame:
		return
	_poll_frame = frame
	var tree := get_tree()
	if tree == null:
		return
	var scene := tree.current_scene
	poll_player = null
	if scene != null:
		poll_player = scene.get_node_or_null("Player") as Node3D
	# The eye point is the player's OWN (`PlayerController.get_aim_origin`), not a copy of a height
	# constant kept here: a goblin looking at a crouching player has to look at where the eyes are.
	poll_eyes = Vector3.ZERO
	if poll_player != null:
		if poll_player.has_method("get_aim_origin"):
			poll_eyes = poll_player.call("get_aim_origin")
		else:
			poll_eyes = poll_player.global_position
	poll_items = tree.root.get_node_or_null("DroppedItems")


## True for at most `WAKE_SLOTS_PER_FRAME` bodies on one physics frame: the sleep policy's own
## budget, in the crowd because it is the crowd's number and not a body's.
func take_wake_slot() -> bool:
	var frame := Engine.get_physics_frames()
	if frame != _wake_frame:
		_wake_frame = frame
		_wake_used = 0
	if _wake_used >= WAKE_SLOTS_PER_FRAME:
		return false
	_wake_used += 1
	return true


## A parked body's own report, so `asleep_count` is a counter and the debug screen can read it
## without a walk of the group four times a second. Clamped at zero: a body freed without its
## `_exit_tree` running must not take the count with it.
func note_asleep(on: bool) -> void:
	asleep_count = maxi(asleep_count + (1 if on else -1), 0)


## Solves every registered body against every other, plus the player, once per tick.
func push_tick(_tick: int) -> void:
	if _bodies.is_empty():
		return
	if not ClassDB.class_exists("Bodies") or not ClassDB.class_has_method("Bodies", "push_pairs"):
		return
	var frame := Engine.get_physics_frames()
	if frame == _last_frame:
		return
	_last_frame = frame

	var positions := PackedVector3Array()
	var sims: Array = []
	for sim in _bodies:
		if sim == null:
			continue
		positions.push_back(sim.get_tick_position())
		sims.append(sim)
	# Bodies that went away without unregistering (a freed node) are dropped here as well, so the
	# list cannot grow across a session of spawns and kills.
	if sims.size() != _bodies.size():
		_bodies = sims.duplicate()
	if sims.is_empty():
		return

	var player := _player()
	var has_player := player != null and player.has_method("push")
	if has_player:
		positions.push_back(player.global_position)
	var sizes := PackedVector3Array()
	sizes.resize(positions.size())
	for i in positions.size():
		sizes[i] = BODY

	var deltas: PackedVector3Array = Bodies.push_pairs(positions, sizes)
	if deltas.size() != positions.size():
		return
	for i in sims.size():
		sims[i].push(deltas[i])
	if has_player:
		player.call("push", deltas[deltas.size() - 1])


## The player, if this world has one (a preview or a probe may not). Found per solve rather than
## cached, because a scene rebuild replaces the node and a cached reference would be a dead one.
func _player() -> Node3D:
	var scene := get_tree().current_scene
	if scene == null:
		return null
	return scene.get_node_or_null("Player") as Node3D
