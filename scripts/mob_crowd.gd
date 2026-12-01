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
## The player is an entry like any other: `src/godot_bindings/goblin.cpp`'s `_player()`, put LAST in the array,
## so the last delta is theirs and is pushed once instead of once per goblin leaning on them.
##
## ONCE PER PHYSICS FRAME, not once per call. Every registered body ticks on the same frames (they
## all advance on the same delta), so the first one to tick solves the crowd and the rest of that
## frame's calls are no-ops. The frame is the guard rather than the tick number because a body
## spawned later has its own count — two groups with different numbers would each think they were
## first and solve the crowd twice on the same tick.

## The sim's own body box, the same one the goblin body moves and `Bodies` tests.
const BODY := Vector3(0.6, 1.8, 0.6)

## How often the whole crowd is solved, in seconds. It is the bodies' own tick period: the reference
## applies one tick's worth of separation per tick, and the solve returns exactly one tick's worth
## (up to 0.05 a body), so running it more often shoves the crowd apart harder than the rule says.
##
## It has to be a clock the CROWD owns. Every `MobBody` has its own `accumulator_` and only advances
## it when its own `step()` is called, so tick phase is per body: bodies spawned on different frames
## tick on different frames, a body woken from parking resumes with a stale phase, and the wake
## windows scatter them further. 
## The old guard was the physics FRAME, on the theory that "every registered body ticks on the same
## frames" -- with scattered phases it fired on nearly every frame instead. Measured at a hundred
## bodies: 60.0 solves a second, a full tick's push three times a tick period.
const SOLVE_SECONDS := 0.05

## Bodies the sleep policy may wake into a wake window on ONE physics frame. A hundred parked
## bodies whose windows open on the same frame would arrive at that frame together and read as a
## spike; the reference caps it for the same reason (Paper's `wake-up-inactive.max-per-tick: 8`).
const WAKE_SLOTS_PER_FRAME := 8

## How many bodies of a crowd may stay AWAKE at once. Beyond it the policy parks the idle ones ranked
## furthest from the player, so a big crowd costs by BUDGET rather than by radius: one goblin forty
## blocks away keeps strolling, and the seventieth does not get to stand awake at the player's
## shoulder just because he is inside the line. `goblin_config.hpp`'s `SLEEP_RADIUS` is still the far line --
## a body beyond it parks whenever it is idle, budget or no budget -- so this only ever moves the
## line CLOSER, and a crowd smaller than the budget behaves exactly as it did before.
const SLEEP_BUDGET := 24

## Every registered body sim, in registration order (the player is not in here: they are appended
## per solve, so a player who is respawned is simply found again).
var _bodies: Array = []
## The physics frame the crowd was last solved on, and the seconds accumulated toward the next
## solve. An ACCUMULATOR, not a countdown: `0.05 - 3 * (1/60)` is 5e-18 above zero, so a countdown
## that lands exactly on the period defers a frame and the cycle reads 15 Hz where it should be 20.
var _last_frame := -1
var _solve_accum := 0.0
## Counts registrations, to hand each new body the next tick phase (see `register`).
var _next_phase := 0
## How many bodies the sleep policy has parked right now. A counter, because the bodies report
## their own transitions (`note_asleep`) instead of the debug screen walking the group to ask.
var asleep_count := 0
## The parked sims themselves, as a set: a parked body stays in the solve as an OBSTACLE but must
## not be MOVED by it. `Bodies.push_pairs` answers a velocity per body and `MobBody.push` adds it,
## and a parked body never steps -- so every frame's push would stack in a velocity nothing
## integrates. That is what a goblin "running in place" is (the pose reads velocity) and what one
## flung across the scene when it woke is (the sum of twenty seconds of pushes arriving at once).
var _parked: Dictionary = {}
## Probe hook, off in game: `probes/probe_goblin_swarm.gd -- --no-push` turns the solve off so the
## pair pass can be priced against the same crowd with it on. Nothing in `scripts/` sets it.
var push_disabled := false
## What the solve itself costs, cumulative in microseconds, and how many times it has run. The two
## together are the row a change to the solve has to move: `push_solves` says how often, this says
## what each one costs, and the rate change (60 Hz -> 20 Hz) is the first divided by the second.
var solve_usec := 0
## How many whole-crowd solves have run, cumulative. Read by the swarm probe as a rate, because
## this solve is meant to run once per TICK (20 Hz) and every body's `MobBody` accumulator only
## advances when its own `step()` is called -- so bodies spawned on different frames, or woken from
## parking with a stale phase, tick on different frames
## and the `_last_frame` guard cannot tell a tick apart from a frame. If this reads 40-60 a second
## against a 60 Hz physics rate the solve is running per FRAME, not per tick (docs/mob-plan.md).
var push_solves := 0
## Whether the native `Bodies.push_pairs` exists, resolved once in `_ready`. It used to be asked as
## two `ClassDB` string calls at the top of every body's `push_tick` -- before the frame guard, so
## every registered body paid them every tick even though only the first call of a frame does any
## work. Measured: 12.92 us a crowd call at a hundred bodies against 1.94 us for the cached bool
## (probes/zz_temp_classdb.gd, now deleted), so about 11 us a tick here.
var _push_native := false
## Whether the crowd runs the sleep policy natively (`MobSleep`, over src/engine/sleep_policy.cpp)
## instead of each body running its own copy of it. One call a physics frame for the
## whole crowd, from this node's own `_physics_process` -- which is already before every body -- and
## a park is `set_physics_process(false)` on the body's node, so a parked body costs nothing in
## script at all. The old path is kept while the two are compared (`MobSleep` off is the game as it
## was) and a probe can flip this in one session to A/B them.
var native_sleep := true
## What the sleep pass itself costs, cumulative in microseconds, and how many times it has run:
## `sleep_usec` over the render frames between two readings is the F3 row.
var sleep_usec := 0
var sleep_runs := 0
## The native policy, and each sim's slot in it. A slot is an index the binding hands out and
## reuses; the crowd keeps the mapping because the bodies only know their sim.
var _sleep_policy: RefCounted = null
var _sleep_slot: Dictionary = {}
## The bodies' own physics cost, as the F3 screen reads it. When `profiling` is on, each body adds
## the microseconds its `_physics_process` took to `profile_sum`; the first body to reach a new
## physics frame rolls the finished total into `profile_usec` and clears the sum, so the screen has
## last frame's total and not a half-filled one. It is off unless the screen asks, because the two
## clock reads a body adds are part of the thing being measured: the reading is that much high
## (~0.2 us a body, i.e. under a percent of it).
var profiling := false
var profile_usec := 0
var _profile_sum := 0
var _profile_frame := -1
## The same frame's split, in the phases a body's frame is made of: the 20 Hz decision layer
## (`_advance_ticks`), the steering (`_steer`) and the sim step with its position sample. They add
## up to LESS than `profile_usec`, and the remainder is the answer to the question the split exists
## for: the crowd poll, the sleep test, a parked body's held frame and the damage drain.
var profile_tick_usec := 0
var profile_steer_usec := 0
var profile_step_usec := 0
var _profile_tick_sum := 0
var _profile_steer_sum := 0
var _profile_step_sum := 0
## And the two buckets those were too coarse for: the crowd's push solve inside the tick layer, and
## the three things a body pays outside its decisions -- the crowd poll and sleep test, a parked
## body's hold (the support probe), and the tick-count read with the damage drain. `profile_tick_usec`
## still holds the whole decision layer, so a reader subtracts `push` from it for the decisions.
var profile_push_usec := 0
var profile_poll_usec := 0
var profile_hold_usec := 0
var profile_drain_usec := 0
var _profile_push_sum := 0
var _profile_poll_sum := 0
var _profile_hold_sum := 0
var _profile_drain_sum := 0


## What one body's frame cost, in microseconds of wall clock (the body's `_physics_process`, `goblin_frame.cpp`), and
## how much of it was the tick layer, the steering and the step.
func note_profile(usec: int, tick_us: int = 0, push_us: int = 0, steer_us: int = 0, step_us: int = 0,
		poll_us: int = 0, hold_us: int = 0, drain_us: int = 0) -> void:
	_profile_sum += usec
	_profile_tick_sum += tick_us
	_profile_push_sum += push_us
	_profile_steer_sum += steer_us
	_profile_step_sum += step_us
	_profile_poll_sum += poll_us
	_profile_hold_sum += hold_us
	_profile_drain_sum += drain_us


## The bodies' own RENDER frame, in the same shape as `BodyBatch.get_crowd_clock`: cumulative and
## counted, so a reader diffs two readings and divides by the frames between them. `_process` runs
## once per render frame for every drawn body, parked ones included -- a parked body's pose is held
## and its interpolation ends are equal, but the lerp and the turn still run -- so this is the half of
## a crowd's cost the physics buckets cannot see. Physics is 60 Hz with vsync off, so at 390 fps a
## render frame pays this six or seven times for every one time it pays the `Goblins` row.
var process_usec := 0
var process_frames := 0
var _process_frame := -1


## One body's `_process`, in microseconds, and the render frame it was on. The frame is
## `Engine.get_process_frames()`, not the physics frame: this clock is diffed against the frames the
## batch's own `_process` (and the frame rate) are counted in.
func note_process(usec: int) -> void:
	process_usec += usec
	var frame := Engine.get_process_frames()
	if frame != _process_frame:
		_process_frame = frame
		process_frames += 1
## The frame the wake slots were last handed out on, and how many of them it used.
var _wake_frame := -1
var _wake_used := 0

## The shared per-tick poll, in `push_tick`'s own shape: the first body to reach a physics frame
## resolves what the whole crowd can share ONCE -- the player, the player's eye point and the
## dropped-items node -- and every other body that frame reads it. What it replaces is per BODY per
## tick: the body's own `_player()` (`goblin.cpp`, `current_scene.get_node_or_null("Player")`) in its gaze, and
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
## The distance inside which a body must stay awake because it is one of the budget's nearest, or
## INF while the crowd is no bigger than the budget (and then `SLEEP_RADIUS` is the only line).
var sleep_cutoff := INF
## The physics frame the ranking was last recomputed on, and a reusable buffer for it.
var _cutoff_frame := -1000000
var _distances := PackedFloat32Array()


func _ready() -> void:
	_last_frame = -1
	_push_native = ClassDB.class_exists("Bodies") and ClassDB.class_has_method("Bodies", "push_pairs")
	if ClassDB.class_exists("MobSleep"):
		_sleep_policy = ClassDB.instantiate("MobSleep")
	# BEFORE the bodies, or the countdown is decremented on the frame after they asked and every cycle
	# pays one frame too many: 0.05 s is three frames at 60 Hz, which read as 15 Hz until this was set.
	process_physics_priority = -1000


## The crowd's own clock, and the reason it lives here rather than in the bodies: `push_tick` is
## called by whichever body ticks first, and which body that is moves from frame to frame. This
## counts the seconds down whether or not any body ticks at all.
func _physics_process(delta: float) -> void:
	# Capped at one period plus this frame. Uncapped, every second in which no body ticked (none
	# spawned yet, or all parked) was owed afterwards, and bodies that tick on every physics frame
	# would pay it off at one solve a FRAME: three pushes a tick until the debt was gone.
	_solve_accum = minf(_solve_accum + delta, SOLVE_SECONDS + delta)
	if native_sleep:
		_run_native_sleep(delta)


## The sleep policy's numbers, handed in once by the body, which owns them.
func configure_sleep(knobs: Dictionary) -> void:
	if _sleep_policy == null:
		return
	_sleep_policy.call("configure", knobs)


## A goblin's `MobBody`. Registration is idempotent: a body that is already here is not added twice.
## `owner_id` is the body node's instance id, which the native policy needs to name the node a park
## or a wake belongs to; the old path does not use it. Not `owner`, which is `Node.owner`.
func register(sim: RefCounted, owner_id: int = 0) -> void:
	if sim == null or _bodies.has(sim):
		return
	_bodies.append(sim)
	# Deals the crowd's thinking out over the physics frames of one tick (three at 60 Hz). A batch
	# spawned on one frame otherwise decides on the same frame for as long as it stays awake.
	if sim.has_method("set_tick_phase"):
		var frames := maxi(roundi(Engine.physics_ticks_per_second * SOLVE_SECONDS), 1)
		sim.call("set_tick_phase", (float(_next_phase % frames) + 0.5) / float(frames))
		_next_phase += 1
	if _sleep_policy != null and owner_id != 0:
		var slot := int(_sleep_policy.call("register_body", sim, owner_id))
		if slot >= 0:
			_sleep_slot[sim] = slot


## Called from the goblin's `_exit_tree`: a dead body's sim must not be solved, or pushed, after
## its node is gone.
func unregister(sim: RefCounted) -> void:
	_bodies.erase(sim)
	var slot := int(_sleep_slot.get(sim, -1))
	_sleep_slot.erase(sim)
	if _sleep_policy != null and slot >= 0:
		_sleep_policy.call("unregister", slot)


## The three wake events, pushed by the body when the value CHANGES rather than every frame.
func set_sleep_busy(sim: RefCounted, busy: bool) -> void:
	if _sleep_policy == null:
		return
	var slot := int(_sleep_slot.get(sim, -1))
	if slot >= 0:
		_sleep_policy.call("set_busy", slot, busy)


## An awake window on top of the policy: a hit, or the ground leaving (the support probe is the
## binding's own, so a body only calls this for the first).
func wake_sleep(sim: RefCounted, window: float) -> void:
	if _sleep_policy == null:
		return
	var slot := int(_sleep_slot.get(sim, -1))
	if slot >= 0:
		_sleep_policy.call("wake", slot, window)


## One physics frame of the sleep policy for the whole crowd, and the transitions it asks for.
func _run_native_sleep(delta: float) -> void:
	if _sleep_policy == null:
		return
	# The shared poll resolves the player for everybody, and nothing else calls it on this path: the
	# bodies no longer poll, so it has to happen here before the policy asks where the player is.
	poll_tick()
	var player := poll_player
	var has_player := player != null and is_instance_valid(player)
	var at := player.global_position if has_player else Vector3.ZERO
	var mark := Time.get_ticks_usec()
	var events: PackedInt32Array = _sleep_policy.call("run", delta, at, has_player)
	var hurts: PackedFloat32Array = _sleep_policy.call("get_hurt")
	sleep_usec += Time.get_ticks_usec() - mark
	sleep_runs += 1
	# `slot * 4 + kind`: 1 park, 2 wake, 3 hurt. A node that went away between the pass and the
	# dispatch is skipped -- the slot is freed on the body's own `_exit_tree`, which can run after
	# this frame's pass has already read the body.
	for i in events.size():
		var code := events[i]
		var owner_id := int(_sleep_policy.call("get_owner", code >> 2))
		var node := instance_from_id(owner_id) as Node
		if node == null or not is_instance_valid(node) or not node.is_inside_tree():
			continue
		match code & 3:
			1:
				node.call("_on_native_park")
			2:
				node.call("_on_native_wake")
			3:
				node.call("_take_hurt", hurts[i] if i < hurts.size() else 0.0)


## Resolves the shared poll once per physics frame; every later call this frame returns.
func poll_tick() -> void:
	var frame := Engine.get_physics_frames()
	if frame == _poll_frame:
		return
	_poll_frame = frame
	if profiling:
		if _profile_frame < 0:
			# The frame this window opens on. This is the only writer of `_profile_frame`, so leaving
			# it to the publish branch below is a latch that never opens: it stayed -1 forever, the
			# publish was skipped every frame, and the row read "warming up" for the whole session.
			_profile_frame = frame
		elif frame != _profile_frame:
			profile_usec = _profile_sum
			profile_tick_usec = _profile_tick_sum
			profile_steer_usec = _profile_steer_sum
			profile_step_usec = _profile_step_sum
			profile_push_usec = _profile_push_sum
			profile_poll_usec = _profile_poll_sum
			profile_hold_usec = _profile_hold_sum
			profile_drain_usec = _profile_drain_sum
			_profile_sum = 0
			_profile_tick_sum = 0
			_profile_push_sum = 0
			_profile_steer_sum = 0
			_profile_step_sum = 0
			_profile_poll_sum = 0
			_profile_hold_sum = 0
			_profile_drain_sum = 0
			_profile_frame = frame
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
	_refresh_cutoff(frame)


## The budget's own line: the distance of the SLEEP_BUDGET-th nearest body, so the nearest that many
## stay awake and the rest may park. Recomputed five times a second, because a cutoff is a ranking
## and a body does not move far enough in 0.2 s for the twenty-fourth place to change hands; sorting
## a hundred floats every frame would be cheap but pointless. INF while the crowd fits the budget.
func _refresh_cutoff(frame: int) -> void:
	if frame - _cutoff_frame < 12:
		return
	_cutoff_frame = frame
	if poll_player == null or _bodies.size() <= SLEEP_BUDGET:
		sleep_cutoff = INF
		return
	var here := poll_player.global_position
	_distances.resize(_bodies.size())
	var n := 0
	for sim in _bodies:
		if sim == null or not is_instance_valid(sim):
			continue
		_distances[n] = sim.get_tick_position().distance_to(here)
		n += 1
	if n <= SLEEP_BUDGET:
		sleep_cutoff = INF
		return
	var sorted := _distances.slice(0, n)
	sorted.sort()
	sleep_cutoff = float(sorted[SLEEP_BUDGET - 1])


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
func note_asleep(on: bool, sim: RefCounted = null) -> void:
	asleep_count = maxi(asleep_count + (1 if on else -1), 0)
	if sim == null:
		return
	if on:
		_parked[sim] = true
	else:
		_parked.erase(sim)


## Solves every registered body against every other, plus the player, once per tick.
func push_tick(_tick: int) -> void:
	# Cheapest first, and the capability is a cached field rather than four `ClassDB` string calls: a
	# crowd of a hundred has a hundred of these calls a tick and ninety-nine of them are the frame
	# guard's business, not this one's.
	if _bodies.is_empty() or push_disabled or not _push_native:
		return
	# The tick clock, not the frame: see `SOLVE_SECONDS`. `_last_frame` still guards the same frame
	# being solved twice, which the clock alone would allow on the frame it expires.
	if _solve_accum < SOLVE_SECONDS:
		return
	var frame := Engine.get_physics_frames()
	if frame == _last_frame:
		return
	_last_frame = frame
	_solve_accum = maxf(_solve_accum - SOLVE_SECONDS, 0.0)
	push_solves += 1
	var solve_mark := Time.get_ticks_usec()
	_solve()
	solve_usec += Time.get_ticks_usec() - solve_mark


## The solve itself: every registered body's position into one array, one native batch call, and a
## push back onto the moving bodies. Split out of `push_tick` so the clock above can wrap all of it
## including its early returns.
func _solve() -> void:
	if _bodies.is_empty():
		return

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
		# A sim that went away is also gone from the parked set, or the dict grows for the session.
		for sim in _parked.keys():
			if not is_instance_valid(sim):
				_parked.erase(sim)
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
		# Parked bodies are obstacles here, not movers: see `_parked`.
		if _parked.has(sims[i]):
			continue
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
