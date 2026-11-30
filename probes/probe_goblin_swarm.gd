extends SceneTree
## What a CROWD of goblins costs the CPU: pathfinding and collision at N = 0, 25, 50, 100, 200.
##
## This is not a draw-call probe. `probes/probe_goblin_drawcalls.gd` pins the crowd at six draws
## (one MultiMesh per rig part), and pathfinding and collision submit no geometry at all — a
## planner run is worker time and a collision query is main-thread math. So the number this probe
## is after is FRAME TIME: the goblin share of `TIME_PHYSICS_PROCESS` and `TIME_PROCESS`, and
## whether the worst frame of a twenty-second window stays under the 33 ms a 30 Hz target needs.
##
## Four scenarios per N, each after a two-second settle, each measured over a twenty-second
## window. They isolate the layers from the bottom up:
##
##   render  every goblin's `_physics_process` is OFF, so what is left is the model, the batch and
##           the torch lights — the floor a crowd costs before any behaviour runs.
##   sim     physics is back on, the wander is silenced (`_idle_ticks` pinned) and nobody is angry:
##           the per-tick decision layer, the collision probes and the crowd's own push, with no
##           planner work at all.
##   chase   every goblin is angry at the player (`take_anger`), who stands still: the planner and
##           the crowd field under the real thing, a hundred of them re-planning on their own
##           4-to-11-tick clocks.
##   moving  the same chase, with the player moved four blocks every two seconds round a small
##           square: every answer is invalidated before it is walked, so chases re-plan.
##   wander  the crowd as a SESSION has it: nothing pinned, so every body strolls, looks and asks
##           for its own plans. This is the row a player's "100 goblins" is measured against.
##   baseline / steer off / ticks off / pos off / step on tick / idle 10 hz  the body's own physics
##           frame taken
##           apart on ONE crowd in ONE state. Every window is the `sim` state (standing, idle
##           pinned, no route), so the sim, the collision and the crowd's push are identical in all
##           of them and the only difference is what changes: the decision layer (`_steer` --
##           collision probes, route bookkeeping, hops) removed, the 20 Hz tick layer
##           (`_advance_ticks` -- crowd push, gaze, enemy, loot) removed, the frame's position
##           write removed, or the sim step CALLED once per tick with the elapsed time instead of
##           once per physics frame (same ticks, a third of the calls: what that isolates is the
##           call, not the work). The set repeats twice on the same bodies,
##           so age and position cannot drift onto one side; `baseline` reads the body exactly as
##           the game runs it and is the row the others are subtracted from. The switches are a
##           subclass of `goblin.gd` built here rather than flags inside it, so no gameplay file
##           carries a benchmark's flag. (A first cut compared a no-steer crowd against `wander`:
##           the bodies stood, the pile's mutual push made physics time RISE to 3.29 ms against
##           1.50, and it measured the pile rather than the steering.)
##
## Per scenario it records the mean process/physics time, the FPS, the worst single frame (the
## largest process+physics of the window, which is the main thread's own cost), the draw calls
## (flat, or something is submitting per body), the peak in-flight path jobs, the peak pool queue
## and the planner's own worker cost — `path_ms`/`field_ms` divided by the window's wall seconds is
## "path cores".
##
## The session's nav trace is claimed and muted: a hundred bodies would otherwise write a trace
## line per second each, and the recorder would be the thing being measured.
##
## WINDOWED (the counters come from a real renderer), and slow on purpose: five counts x four
## scenarios x twenty-two seconds is about eight minutes, plus the world settle.
##
##   probes/run_probe_shot.sh probes/probe_goblin_swarm.gd 1200
##
## or, without touching the saved world (this probe writes none):
##
##   "$GODOT" --path . --script res://probes/probe_goblin_swarm.gd
##
## `-- --arms` skips the six scenarios and runs only the two windows that price the 20 Hz layer
## (`baseline` and `ticks off`), on every count given: the difference at 25 against the difference
## at 200 is the curve that says whether that layer is shared work or per-body work.

const GOBLIN_SCRIPT := "res://scripts/goblin.gd"
const MODEL_SCRIPT := "res://scripts/goblin_model.gd"
const MODEL_PATH := "res://assets/models/Goblin.obj"
const NAV_TRACE := "res://scripts/nav_trace.gd"
const COUNTS := [0, 25, 50, 100, 200]
const WINDOW_SECONDS := 20.0
const SETTLE_SECONDS := 2.0
## Close enough that the bodies are always leaning on each other: the crowd's push, and the
## collision resolver's own multi-box queries, are half of what this measures.
const SPACING := 1.2
const COLUMNS := 14
## How far from the player the crowd is put. It has to be inside the goblin's FOLLOW RANGE — a
## target further off than that is forgotten on the first tick and the scenario measures nothing —
## and well outside the 1.45-block attack reach, or the crowd arrives before the settle is over
## and the scenario measures melee. `data/mobs.json`'s follow range is the number that decides it.
const CROWD_DISTANCE := 12.0
## The scenarios, in order: `render` is the crowd's draw cost with the sim off, `sim` the body's
## own tick cost, `paths` the planner's with a hundred bodies asking at once, and the two chases
## the decision layer on top of that.
## `wander` is the crowd as a SESSION has it, and it was missing for a while: `sim` and the two
## chases pin `_idle_ticks`, which is what makes them a clean measurement of the tick layer -- and
## what makes every body in them STAND STILL. A player's spawn button produces bodies that walk,
## look about and ask for strolls, and that is measurably dearer than the standing crowd this probe
## used to report (`docs/mob-plan.md` item 7).
const SCENARIOS := ["render", "sim", "paths", "chase", "moving chase", "wander"]
## `-- --arms`: the two windows that price the 20 Hz tick layer, and nothing else. Run them across
## counts and the layer's cost per N is baseline minus `ticks off`; a cost that is SHARED across the
## crowd is flat in the bodies it serves, and one that is per-body is proportional to them.
const LAYER_ARMS := [
	[BASELINE, {}],
	[TICKS_OFF, {"skip_ticks": true}],
	[MC_FREEZE, {"sleep_when_idle": true, "sleep_radius": MC_RANGE}],
	[MC_1HZ, {"sleep_when_idle": true, "sleep_radius": MC_RANGE, "sleep_policy": 1}],
	[MC_WINDOW, {"sleep_when_idle": true, "sleep_radius": MC_RANGE, "sleep_policy": 2}],
	[MC_128, {"sleep_when_idle": true, "sleep_radius": 128.0}],
]
## The arms run on their own crowd (see the header), each with one flag set and the rest clear, so
## the first is the body as the game runs it and every other is one thing removed from it. The
## pairs alternate, so one noisy window cannot decide it.
const BASELINE := "baseline"
const STEER_OFF := "steer off"
const TICKS_OFF := "ticks off"
const POSITION_OFF := "pos off"
const STEP_ON_TICK := "step on tick"
const STEP_OFF := "step off"
## A goblin with no route and no enemy ticks its layer and its sim at 10 Hz instead of 20, with the
## time it was owed: the same ticks, half the calls. Close or busy goblins are untouched.
const IDLE_10HZ := "idle 10 hz"
## A goblin with no route, no plan in flight, nobody to fight and the player not near runs NOTHING:
## no tick layer and no sim step until one of those changes or it is hurt. The only thing that still
## runs is the damage drain, because a hit from behind is exactly how a sleeping body has to wake.
const SLEEP := "sleep"
## Where the decision layer's 5 us a tick goes, one piece at a time: the player poll (a node lookup
## and a distance PER BODY PER TICK), the item scan (every fifth tick), and the plan expiry. The
## three rolls the layer does are chances per tick and cost nothing; the polling around them is
## what the arms price.
const GAZE_OFF := "gaze off"
const LOOT_OFF := "loot off"
const PLAN_OFF := "plan off"
## The shared per-tick poll, in the shape `MobCrowd::push_tick` already has: the FIRST body to hit a
## tick resolves what is near ONCE for the set -- the player node, the player's eye point, the
## dropped-items node -- and every other body reads that. Each body stops asking `_player()`
## (`current_scene.get_node_or_null("Player")`), recomputing the eye, and `_dropped_items()`
## (`get_node_or_null("/root/Main/DroppedItems")`, four times a second through `_start_loot`).
const SHARED_POLL := "shared poll"
## The focused set for the poll: what it must beat (baseline), what the layer costs whole
## (`ticks off`), and the piece it replaces (`gaze off`).
const POLL_ARMS := [
	[BASELINE, {}],
	[TICKS_OFF, {"skip_ticks": true}],
	[SHARED_POLL, {"use_poll": true}],
	[GAZE_OFF, {"skip_gaze": true}],
]
## The Minecraft numbers, as the policies vanilla and Paper actually run them. Vanilla has no sleep
## state at all: a mob's inactivity counter passes 100 ticks and it stops walking randomly, and its
## counter resets only on a player within 32 blocks or on damage; the tick is only skipped by the
## simulation distance, and the body is DELETED at 128 blocks. Paper's activation range is the real
## sleep: 32 blocks for monsters full rate, `1 tick per second` outside it, plus a wake window of 100
## ticks every 400 to keep a distant crowd alive, at most 8 bodies woken per tick. The radius is 40
## and not 32 here because a goblin's follow range is 35: a sleeper inside its own aggro range would
## simply never notice the player, so sleep has to begin outside it.
const MC_RANGE := 40.0
## Sleep and run nothing at all outside the radius.
const MC_FREEZE := "mc freeze 40"
## Paper's reduced rate: outside the radius the body is handed one tick a second, so it moves at a
## twentieth of speed instead of not at all.
const MC_1HZ := "mc 1hz 40"
## Paper's `wake-up-inactive`: parked, then a full-rate window of 100 ticks every 400, eight bodies a
## tick at most, so the crowd is alive in glimpses instead of motionless.
const MC_WINDOW := "mc window 40"
## Vanilla's 128-block despawn distance used as the sleep radius: nothing this side of one and a
## half chunks parks, which is what the despawn rule alone buys a crowd standing 64 blocks off.
const MC_128 := "mc 128"
## The crowd's own count, which is what the debug screen's `Asleep` row reads: a disagreement
## between it and `asleep_n` would be a counter drifting from the bodies.
func _crowd_asleep() -> String:
	if root == null:
		return "-"
	var crowd: Node = root.get_node_or_null("Main/MobCrowd")
	if crowd == null:
		return "-"
	return str(crowd.get("asleep_count"))


## How many rounds of the whole set. Two, so every arm is read against the baseline twice.
const SWITCH_ROUNDS := 2
## One change per arm, in the order they are run: nothing, the decision layer removed, the tick
## layer removed, the position write removed, the sim step CALLED ONCE PER TICK instead of once per
## physics frame (same total time, same ticks, a third of the calls), and the sim step removed
## altogether (with the 20 Hz layer still driven at its own cadence, so the pair prices
## `PlayerSim`'s tick work and nothing else). `baseline` is the body as
## the game runs it -- if the copy of `_physics_process` this instrument carries has drifted from
## `goblin.gd`, this row disagrees with `sim` and says so.
const SWITCHES := [
	[BASELINE, {}],
	[STEER_OFF, {"skip_steer": true}],
	[TICKS_OFF, {"skip_ticks": true}],
	[POSITION_OFF, {"skip_position": true}],
	[STEP_ON_TICK, {"pump_on_tick": true}],
	[STEP_OFF, {"skip_step": true}],
	[IDLE_10HZ, {"idle_10hz": true}],
	[SLEEP, {"sleep_when_idle": true}],
	[GAZE_OFF, {"skip_gaze": true}],
	[LOOT_OFF, {"skip_loot": true}],
	[PLAN_OFF, {"skip_plan": true}],
	[SHARED_POLL, {"use_poll": true}],
]
## The largest height difference from the crowd's own centre a stand may have: a body on the far
## side of a slope is a different experiment.
const STAND_SLACK := 2
## Pinned into `_idle_ticks`: a body that never rolls a stroll.
const SILENCED_IDLE := 1000000
## How often, and how far, the player steps in the moving scenario. A four-block hop every two
## seconds round a square keeps them inside the chase leash (35 blocks) while invalidating every
## plan that was made for the last spot.
const MOVE_EVERY := 2.0
const MOVE_STEP := 4.0
const TARGET_FRAME_MS := 33.0

## `-- --ladder`: the crowd built up from the floor, one subsystem per window, so the table reads as
## what each part of a goblin costs instead of one total for the whole body.
##
## Every rung is a PREFIX of the body's own `_frame_body`, and the last one CALLS it, so the bottom
## row is a mesh and the top row is provably the body the game runs. The crowd is left until the
## `crowd` rung (`_crowd` null, unregistered), because `_advance_ticks` calls `push_tick` itself when
## a body has one -- registered earlier, the `tick` rung would already carry the mutual push and the
## `crowd` rung would price only the poll. `plan` is the one rung that unpins `_idle_ticks`, which is
## what lets a body roll a stroll and ask the planner.
##
## The bodies are reset between rungs rather than re-spawned: `_ready` is where the model, the sim
## and the registration happen, so a spawn per rung would put model builds in the window. Instead
## every rung starts from the same laid-out grid with routes, anger, idle clock and sleep state
## cleared, and a row is the row above it plus one subsystem.
##
## `empty` is the same world at the same spot with no goblins, measured first: a row's goblin share
## is the row minus that, and without it a chunk install or a fluid tick reads as a goblin cost.
const LADDER := [
	["mesh", "no body frame: draws, textures, the model's own pose"],
	["step", "+gravity, the collision resolver, the position write"],
	["tick", "+the 20 Hz clock (idle timer, gaze, item scan, plan expiry) and the damage drain"],
	["steer", "+the decision layer: collision probes, hops, route bookkeeping"],
	["crowd", "+the shared poll and the mutual push (and the budget's ranking)"],
	["plan", "+the wander, so a body that rolls a stroll asks the planner"],
	["sleep", "the game's own `_frame_body`: the sleep policy on top of all of it"],
]

var ok := true
## The sweep as run. `-- --quick` (after the script path) runs two counts over a five-second
## window, which proves the probe and its four scenarios before paying for the whole table.
var counts: Array = COUNTS
var window := WINDOW_SECONDS
## `-- --arms`: only the two windows that price the 20 Hz layer (see LAYER_ARMS).
var arms_only := false
## How far from the player the crowd is put. Overridden by `-- --dist=64`, which the Minecraft arms
## need: a 40-block sleep radius cannot park a crowd standing 12 blocks away.
var crowd_distance := CROWD_DISTANCE
## `-- --switch-arms`: the full SWITCHES list without the six scenarios, so one diagnostic set can
## be run on its own. `--arms` is the Minecraft set.
var switch_only := false
## `-- --poll-arms`: the shared-poll set on its own (see POLL_ARMS).
var poll_only := false
## `-- --game-sleep`: leave `goblin.gd`'s own sleep policy ON for the arm crowd (the arms
## otherwise disable it, because they price the awake body). Used to check the GAME's wake
## path with `_wake_check`'s teleport, not to price anything.
var game_sleep := false
## `-- --support`: a parked crowd whose floor is taken away, to check that a body nobody is
## stepping notices on its own support probe (`goblin.gd`'s `SLEEP_SUPPORT_EVERY`) instead of
## hanging until its next 20 s wake window.
var support_only := false
## `-- --no-support`: the same removal with each parked body's support probe pushed out of reach,
## which is what the crowd did before the probe existed -- the negative control for `--support`.
var no_support := false
## `-- --tiers`: the sleep policy's own readings at two player distances, on the game's script.
## `--at=50,95` picks them; the ranges in `tier_distances` are blocks from the crowd's centre.
var tiers_only := false
var tier_distances: Array[float] = [50.0, 95.0]
var tier_wait := 24.0
## `-- --no-push`: turn `MobCrowd.push_tick` off, so the O(n^2) pair solve can be priced
## against the same crowd with it on.
var no_push := false
## `-- --native-sleep`: run the crowd's sleep policy through `MobSleep` (`MobCrowd.native_sleep`)
## instead of each body running its own copy. Flipped before any body spawns, because a body
## registers its native slot in `_ready`; the old path is `--tiers` without the flag.
var native_sleep_arg := false
## `-- --world`: the same world, no goblins. See `_run_world`.
var world_only := false
## `-- --tick-prof`: time INSIDE `_advance_ticks` on the arm crowd -- one number per sub-call
## (`_update_gaze`, `_update_enemy`, the loot look, the loot walk, plan expiry) against the whole
## call -- so an arm that says the 20 Hz layer is dear can be followed to the line that is. The
## timers are in the probe's own subclass, so `goblin.gd` carries nothing for them.
var tick_prof_arg := false
## `-- --session`: a whole SESSION, not a rung. The real main scene, streamed, with `--n=` goblins in
## view and the player walking a small square, so chunk loading, meshing, lighting and the renderer
## are all doing their own work while the frame is read. The crowd's part is the crowd's OWN
## `profile_usec` (its bodies' `_physics_process`, summed, per physics frame) rather than a
## subtraction, and the world's part is the engine's per-frame phase table, which prints at exit.
var session_only := false
## `-- --walk=`: how far the session's player steps each time. It has to clear a CHUNK (32 blocks)
## to make the world stream at all -- a step inside one chunk is a walk with nothing to load, which
## is what the first cut measured (chunk_load_unload 0.001 ms, i.e. a settled world).
var walk_step := 40.0
## `-- --bare`: the same crowd with NO per-body model tree -- a host node and its `MobBody`, no
## `Model`, no parts, no batch slot -- so a frame can be split into "the bodies exist" and "the
## bodies are drawn and posed". The body script guards every use of its `Model`, so the sim, the
## tick layer and the crowd are all that is left.
var bare_hosts := false
## `-- --head`: print one body's head state whenever it changes, through the tiers window. A parked
## goblin's head runs no ticks, so this is how the look cycle is watched rather than inferred.
var head_trace := false
var _head_last := {}
## `-- --wake`: park a crowd past the line, walk the player in, and time each body's wake. See
## `_run_wake`.
var wake_only := false
## `-- --slip`: print the frame a PARKED body's speed goes past `SLEEP_STILL_SPEED`, with whether the
## crowd has it in its `_parked` set. That separates "the push is reaching a body it thinks is
## parked" from "the body is not in the set at all".
var slip_trace := false
## `-- --shove`: does a hit survive the frame a body parks, now that parking zeroes its velocity?
## See `_run_shove`.
var shove_only := false
var _slip_prev: Dictionary = {}
var _slip_was_asleep: Dictionary = {}

## `-- --ladder`: the cost table, one subsystem per window (see `LADDER`).
var ladder_only := false
## The ranges the ladder is read at: one where the player stands among the crowd, one outside the
## sleep radius where the policy parks them. `--at=` overrides it.
var ladder_spots: Array[float] = [12.0, 60.0]
## Whether `--window=` was given, so the ladder can pick its own shorter window otherwise.
var seen_window := false


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	if args.has("--quick"):
		counts = [25]
		window = 3.0
	# `-- --n=0 --n=100 --window=20` sweeps just those counts; a lone `--n=100` is the crowd.
	var seen_n := false
	for arg in args:
		if arg.begins_with("--n="):
			if not seen_n:
				counts = []
				seen_n = true
			counts.append(int(arg.trim_prefix("--n=")))
		elif arg.begins_with("--window="):
			window = float(arg.trim_prefix("--window="))
			seen_window = true
		elif arg.begins_with("--dist="):
			crowd_distance = float(arg.trim_prefix("--dist="))
		elif arg == "--arms":
			arms_only = true
		elif arg == "--switch-arms":
			switch_only = true
			arms_only = true
		elif arg == "--game-sleep":
			game_sleep = true
		elif arg == "--poll-arms":
			poll_only = true
			arms_only = true
		elif arg == "--support":
			support_only = true
		elif arg == "--no-support":
			support_only = true
			no_support = true
		elif arg == "--tiers":
			tiers_only = true
		elif arg == "--world":
			world_only = true
		elif arg == "--tick-prof":
			tick_prof_arg = true
		elif arg == "--session":
			session_only = true
			seen_window = true
		elif arg.begins_with("--walk="):
			walk_step = float(arg.trim_prefix("--walk="))
		elif arg == "--bare":
			bare_hosts = true
		elif arg == "--head":
			head_trace = true
		elif arg == "--wake":
			wake_only = true
		elif arg == "--slip":
			slip_trace = true
		elif arg == "--shove":
			shove_only = true
		elif arg == "--ladder":
			ladder_only = true
		elif arg.begins_with("--at="):
			tier_distances = []
			ladder_spots = []
			for part in arg.trim_prefix("--at=").split(","):
				tier_distances.append(float(part))
				ladder_spots.append(float(part))
		elif arg.begins_with("--tier-wait="):
			tier_wait = float(arg.trim_prefix("--tier-wait="))
		elif arg == "--no-push":
			no_push = true
		elif arg == "--native-sleep":
			native_sleep_arg = true
	if ladder_only and not seen_n:
		# A hundred unless told otherwise: a cost table is only a table if every row has the same
		# crowd in it, and the default sweep's five counts are five tables.
		counts = [100]
	if ladder_only and not seen_window:
		# Nine seconds a rung, not twenty: a rung is a difference between two rows of the same
		# crowd, and at a hundred bodies nine seconds is five hundred physics frames of it.
		window = 9.0
	if ladder_only:
		_run_ladder()
		return
	if support_only:
		_run_support()
		return
	if shove_only:
		_run_shove()
		return
	if wake_only:
		_run_wake()
		return
	if session_only:
		_run_session()
		return
	if world_only:
		_run_world()
		return
	if tiers_only:
		_run_tiers()
		return
	_run()


func _seconds(seconds: float) -> void:
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < seconds:
		await process_frame


## The top surface of a column, as the feet position standing on it.
func _surface(cm: Node, around: Vector3) -> Vector3:
	var x := floori(around.x)
	var z := floori(around.z)
	var y := floori(around.y) + 24
	while y > 0:
		if cm.get_block(x, y, z) != 0:
			return Vector3(float(x) + 0.5, float(y + 1), float(z) + 0.5)
		y -= 1
	return Vector3.INF


## One goblin, built the way `probes/probe_goblin_drawcalls.gd` builds one (which is the way
## `scripts/goblin_spawn.gd` does): the entity body carrying goblin.gd in the two groups, and the
## Model child the model script draws with.
func _spawn_goblin(parent: Node, at: Vector3, mesh: Mesh, body_script: Script,
		model_script: Script) -> Node3D:
	var body := Node3D.new()
	body.name = "Goblin"
	body.set_script(body_script)
	body.add_to_group("pose_clone")
	body.add_to_group("goblin")
	body.position = at
	parent.add_child(body)
	if model_script != null and mesh != null:
		var model := Node3D.new()
		model.name = "Model"
		model.set_script(model_script)
		model.set("source_mesh", mesh)
		body.add_child(model)
	# IMMORTAL, and only because this is a benchmark: a body that falls four blocks takes a
	# half-heart, and one that dies is freed and stops being part of the crowd — which turns a
	# measurement of a hundred goblins into a measurement of ninety. `_take_hurt` still runs, so
	# the receiving chain is still in the frame; it just cannot empty the bar.
	body.set("_max_health", 1000000.0)
	body.set("_health", 1000000.0)
	return body


## `count` goblins in a grid centred on `origin`, packed at SPACING so they are always touching.
func _spawn_grid(cm: Node, parent: Node, origin: Vector3, count: int, mesh: Mesh,
		body_script: Script, model_script: Script) -> Array[Node3D]:
	var bodies: Array[Node3D] = []
	if count <= 0:
		return bodies
	var columns := mini(count, COLUMNS)
	var rows := ceili(float(count) / float(COLUMNS))
	for i in count:
		var col := i % COLUMNS
		var row := floori(float(i) / float(COLUMNS))
		var at := origin + Vector3((float(col) - float(columns - 1) * 0.5) * SPACING, 0.0,
			(float(row) - float(rows - 1) * 0.5) * SPACING)
		# Each body on ITS OWN column's ground, and only where that ground is at the crowd's own
		# level: one height for the whole grid puts the far side of it over a slope or a drop, and
		# a body on a hillside is not one of a crowd standing in one area.
		var ground := _surface(cm, Vector3(at.x, origin.y, at.z))
		if ground == Vector3.INF:
			continue
		if absf(ground.y - origin.y) > float(STAND_SLACK):
			continue
		bodies.append(_spawn_goblin(parent, ground + Vector3(0.0, 0.5, 0.0), mesh, body_script,
			model_script))
	return bodies


## Waits for the world to stop streaming, so a generation install is not measured as a goblin.
func _settle_world(cm: Node, limit_seconds: float) -> void:
	var t0 := Time.get_ticks_usec()
	while cm.has_method("has_pending_mesh_work") and bool(cm.call("has_pending_mesh_work")):
		await process_frame
		if float(Time.get_ticks_usec() - t0) / 1_000_000.0 > limit_seconds:
			return


func _goblins(scene: Node) -> Array[Node]:
	var found: Array[Node] = []
	for node in scene.get_tree().get_nodes_in_group("goblin"):
		if scene.is_ancestor_of(node):
			found.append(node)
	return found


## The pool's counters, as the scenario delta and the peak are taken from.
func _pool(cm: Node) -> Dictionary:
	if not cm.has_method("get_pool_stats"):
		return {}
	return cm.get_pool_stats()


func _num(stats: Dictionary, key: String) -> float:
	return float(stats.get(key, 0.0))


## One scenario's twenty-second window.
## The 20 Hz layer's own interior, from the timers the probe's subclass puts around each sub-call.
## Reported per call, because a window changes how many calls a body makes, not what one costs.
func _print_tick_profile(bodies: Array) -> void:
	var sums := {}
	var calls := 0
	for body in bodies:
		if not is_instance_valid(body):
			continue
		var prof: Dictionary = body.get("tprof")
		calls += int(prof.get("calls", 0))
		for key in prof:
			if key == "calls":
				continue
			sums[key] = int(sums.get(key, 0)) + int(prof[key])
	for body in bodies:
		if is_instance_valid(body):
			body.set("tprof", {})
	if calls == 0:
		return
	var line := "PROBE tickprof calls=%d per_call_us=%.1f" \
		% [calls, float(sums.get("total_us", 0)) / float(calls)]
	var frames := float(sums.get("frames", 0))
	if frames > 0.0:
		line += " frame_us=%.1f" % [float(sums.get("frame_us", 0)) / frames]
	for key in ["gaze", "enemy", "loot_look", "loot_travel", "expire"]:
		line += " %s=%.1f" % [key, float(sums.get(key, 0)) / float(calls)]
	print(line)


func _measure(cm: Node, bodies: Array[Node3D], player: Node3D, scenario: String,
		moving: bool) -> void:
	await _seconds(SETTLE_SECONDS)
	var before := _pool(cm)
	var pending_max := 0
	var queue_max := 0
	var worst_ms := 0.0
	var process_sum := 0.0
	var physics_sum := 0.0
	var draws := 0
	var frames := 0
	var window_start := Time.get_ticks_usec()
	var next_move := MOVE_EVERY
	var square := [Vector3(MOVE_STEP, 0.0, 0.0), Vector3(0.0, 0.0, MOVE_STEP),
		Vector3(-MOVE_STEP, 0.0, 0.0), Vector3(0.0, 0.0, -MOVE_STEP)]
	var corner := 0
	while float(Time.get_ticks_usec() - window_start) / 1_000_000.0 < window:
		await process_frame
		frames += 1
		var process_ms := float(Performance.get_monitor(Performance.TIME_PROCESS)) * 1000.0
		var physics_ms := float(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS)) * 1000.0
		process_sum += process_ms
		physics_sum += physics_ms
		worst_ms = maxf(worst_ms, process_ms + physics_ms)
		draws = int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))
		if cm.has_method("get_pending_paths"):
			pending_max = maxi(pending_max, int(cm.call("get_pending_paths")))
		var pool := _pool(cm)
		queue_max = maxi(queue_max, int(_num(pool, "queue_size")))
		if scenario == "paths":
			# The planner's own load, with the chase's decisions out of the way: every body that has
			# neither a route nor a job in flight asks for one toward where the player is now, so the
			# window is a hundred concurrent asks against the admission cap, not a hundred wanderers.
			var target := player.global_position
			for body in bodies:
				if not is_instance_valid(body) or int(body.get("_job")) != 0:
					continue
				if not (body.get("_route") as Array).is_empty():
					continue
				body.call("walk_to", target)
		if moving and float(Time.get_ticks_usec() - window_start) / 1_000_000.0 >= next_move:
			next_move += MOVE_EVERY
			var step: Vector3 = square[corner % square.size()]
			corner += 1
			if player.has_method("teleport_to"):
				player.call("teleport_to", player.global_position + step)
	var after := _pool(cm)
	var wall := float(Time.get_ticks_usec() - window_start) / 1_000_000.0
	var path_ms := _num(after, "path_ms") - _num(before, "path_ms")
	var field_ms := _num(after, "field_ms") - _num(before, "field_ms")
	var path_tasks := int(_num(after, "path_tasks") - _num(before, "path_tasks"))
	var field_builds := 0
	if cm.has_method("get_flow_stats"):
		field_builds = int(float(cm.call("get_flow_stats").get("builds", 0.0)))
	var fps := Engine.get_frames_per_second()
	print("PROBE swarm n=%-3d %-12s process_ms=%.2f physics_ms=%.2f fps=%d worst_ms=%.2f "
		% [bodies.size(), scenario, process_sum / maxf(float(frames), 1.0),
			physics_sum / maxf(float(frames), 1.0), fps, worst_ms]
		+ "draws=%d pending_max=%d queue_max=%d path_ms=%.1f field_ms=%.1f path_tasks=%d "
			% [draws, pending_max, queue_max, path_ms, field_ms, path_tasks]
		+ "field_builds=%d cores=%.2f" % [field_builds, (path_ms + field_ms) / (wall * 1000.0)])
	if scenario == "moving chase" and worst_ms > TARGET_FRAME_MS:
		# Not a hard failure — the point of the probe is to report the number — but it is the bar,
		# so it is said out loud.
		print("PROBE NOTE: a path-related frame over %.0f ms in the moving-chase window (%.2f ms)"
			% [TARGET_FRAME_MS, worst_ms])
	# One body's own state, so a scenario that quietly did nothing is visible in the table rather
	# than inferred from a suspiciously cheap column: a chase with `enemy=null` measures the
	# wander, and `sim=null` measures an empty scene.
	if not bodies.is_empty() and is_instance_valid(bodies[0]):
		var sample := bodies[0]
		var angry := 0
		for body in bodies:
			if is_instance_valid(body) and body.get("_enemy") != null:
				angry += 1
		var paths: Dictionary = {}
		if cm.has_method("get_path_stats"):
			paths = cm.call("get_path_stats")
		var poll_gap := -1.0
		if root != null:
			var crowd_node: Node = root.get_node_or_null("Main/MobCrowd")
			if crowd_node != null and player != null:
				var eyes_now = crowd_node.get("poll_eyes")
				if eyes_now is Vector3 and eyes_now != Vector3.ZERO:
					poll_gap = player.global_position.distance_to(eyes_now)
		var parked_n := 0
		for parked_body in bodies:
			if parked_body.get("_asleep") == true:
				parked_n += 1
		print("PROBE state n=%-3d %-12s sim=%s enemy=%s angry=%d job=%d route=%d wait=%d "
			% [bodies.size(), scenario, str(sample.get("_sim") != null),
				str(sample.get("_enemy") != null), angry, int(sample.get("_job")),
				sample.get("_route").size(), int(sample.get("_chase_wait_ticks"))]
			+ "ticks=%d paths=%s asleep=%s asleep_n=%d/%d crowd_asleep=%s poll_gap=%.2f dist=%.1f park=%s pump=%s pol=%s pump_us(adv/steer/step)=%s/%s/%s"
			% [int(sample.get("_last_ticks")), str(paths), str(sample.get("_asleep")),
				parked_n, bodies.size(), _crowd_asleep(), poll_gap,
				sample.global_position.distance_to(player.global_position),
				str(sample.get("sleep_parks")),
				str(sample.get("sleep_pumps")), str(sample.get("sleep_policy")),
				str(sample.get("pump_adv_us")), str(sample.get("pump_steer_us")),
				str(sample.get("pump_step_us"))])


## A goblin whose three expensive halves can each be switched off from the probe: the decision
## layer (`skip_steer`), the 20 Hz tick layer (`skip_ticks`) and the per-frame position write
## (`skip_position`). Everything else -- the sim step, the collision inside it, the crowd
## registration, the damage drain -- stays the body's own, so a window with every flag clear is the
## body as the game runs it and a window with one set prices that one thing.
##
## `_physics_process` is REPEATED here, not wrapped: the position write is a line inside it, so
## there is nothing to call around. That copy is the one cost of this instrument -- if `goblin.gd`'s
## `_physics_process` grows a line, this arm measures an older body until the copy is updated. It is
## checked against the game by the baseline window (`baseline`), which must read the same as `sim`.
##
## `skip_position` clears the write in BOTH places it is done -- `_physics_process` at 60 Hz and
## `_process` at the render rate -- because clearing only the physics one would measure nothing: the
## body's `_process` rewrites the same transform on almost every frame anyway.
##
## Built as a subclass HERE rather than as switches inside `goblin.gd`: the arms cannot reach the
## game, because nothing the player runs loads this script, and no gameplay file carries a
## benchmark's flag.
func _switchable_script(base: Script) -> Script:
	var derived := GDScript.new()
	derived.source_code = ("extends \"%s\"\n\n" % base.resource_path
		+ "var skip_steer := false\n"
		+ "var skip_ticks := false\n"
		+ "var skip_position := false\n"
		+ "var pump_on_tick := false\n"
		+ "var skip_step := false\n"
		+ "var idle_10hz := false\n"
		+ "var sleep_when_idle := false\n"
		+ "var sleep_radius := 6.0\n"
		+ "var sleep_policy := 0\n"
		+ "var sleep_total := 0.0\n"
		+ "var sleep_window := 0.0\n"
		+ "var skip_gaze := false\n"
		+ "var skip_loot := false\n"
		+ "var skip_plan := false\n"
		# The arms price the AWAKE body's decision layer, so the game's own sleep policy
		# (40 blocks, `goblin.gd`'s `_sleep_frame`) is off for them: a 40-block policy would
		# park the crowd at the 64-block distance the Minecraft arms run at and every arm
		# would then be measuring sleep.
		+ "var no_game_sleep := true\n"
		+ "var use_poll := false\n"
		+ "var probe_poll: Dictionary = {}\n"
		+ "var sleep_parks := 0\n"
		+ "var sleep_pumps := 0\n"
		+ "var pump_adv_us := 0\n"
		+ "var pump_steer_us := 0\n"
		+ "var pump_step_us := 0\n"
		+ "var probe_gate: Dictionary = {}\n"
		+ "var probe_player: Node3D = null\n"
		+ "var fed_total := 0.0\n"
		+ "var pumps := 0\n"
		+ "var layer_ticks := 0\n"
		+ "var tick_prof := false\n"
		+ "var tprof: Dictionary = {}\n\n"
		+ "func _tprof(name: String, t0: int) -> void:\n"
		+ "\ttprof[name] = int(tprof.get(name, 0)) + (Time.get_ticks_usec() - t0)\n\n"
		+ "func _advance_ticks(ticks: int) -> void:\n"
		+ "\tif not tick_prof:\n\t\tsuper(ticks)\n\t\treturn\n"
		+ "\tvar t0 := Time.get_ticks_usec()\n"
		+ "\tsuper(ticks)\n"
		+ "\ttprof[\"total_us\"] = int(tprof.get(\"total_us\", 0)) + (Time.get_ticks_usec() - t0)\n"
		+ "\ttprof[\"calls\"] = int(tprof.get(\"calls\", 0)) + 1\n\n"
		+ "func _update_enemy(ticks: int) -> void:\n"
		+ "\tif not tick_prof:\n\t\tsuper(ticks)\n\t\treturn\n"
		+ "\tvar t0 := Time.get_ticks_usec()\n\tsuper(ticks)\n\t_tprof(\"enemy\", t0)\n\n"
		+ "func _loot_travel() -> void:\n"
		+ "\tif not tick_prof:\n\t\tsuper()\n\t\treturn\n"
		+ "\tvar t0 := Time.get_ticks_usec()\n\tsuper()\n\t_tprof(\"loot_travel\", t0)\n\n"
		+ "func _physics_process(delta: float) -> void:\n"
		+ "\tif _sim == null:\n\t\treturn\n"
		# A body's WHOLE frame, in microseconds, so a change inside the sim can be priced the way
		# the arms cannot: wall clock around the caller, not the engine's physics monitor, whose
		# reading moves 40% between runs of the SAME build.
		+ "\tvar tf := Time.get_ticks_usec() if tick_prof else 0\n"
		+ "\tif not no_game_sleep and _sleep_frame(delta):\n\t\treturn\n"
		+ "\tif use_poll:\n\t\t_poll_refresh()\n"
		# Sleep, in the three shapes the policy can take (see MC_FREEZE/1HZ/WINDOW). `_job` is part of
		# the awake test and not an afterthought -- a plan in flight is claimed in `_steer`, which a
		# sleeping body does not run, so a body that asked for a route and then slept would wait for
		# it forever.
		+ "\tif _sleep_pass(delta):\n\t\treturn\n"
		# The demoted cadence: a body with no route, no plan in flight and nobody to fight decides
		# and steps at 10 Hz, handed exactly the time it is owed, so the sim runs the same ticks
		# from half the calls. A body that is close or busy falls through to the body's own frame
		# unchanged. The deficit
		# is `fed_total - pumps * 0.05` -- the time the sim's own accumulator is holding -- because
		# feeding the raw accumulated delta would run an extra tick per pump (see the notes on the
		# `step on tick` arm).
		+ "\tif idle_10hz and _route.is_empty() and _job == 0 and _enemy == null:\n"
		+ "\t\tfed_total += delta\n"
		+ "\t\tvar owed := fed_total - float(pumps) * 0.05\n"
		+ "\t\tif owed < 0.1 - 0.0001:\n"
		+ "\t\t\t_drawn_prev = _drawn_cur\n"
		+ "\t\t\treturn\n"
		+ "\t\tvar ran := int(round(owed / 0.05))\n"
		+ "\t\tpumps += ran\n"
		+ "\t\t_advance_ticks(ran)\n"
		+ "\t\t_steer()\n"
		+ "\t\t_sim.step(owed, _wish, _jump, false, false, _yaw, get_speed_multiplier())\n"
		+ "\t\t_jump = false\n"
		+ "\t\t_last_ticks = int(_sim.get_tick_count())\n"
		+ "\t\t_drawn_prev = _drawn_cur\n"
		+ "\t\t_drawn_cur = _sim.get_position()\n"
		+ "\t\tif not skip_position:\n\t\t\tglobal_position = _drawn_cur\n"
		+ "\t\tvar quiet_hurt: float = float(_sim.consume_damage())\n"
		+ "\t\tif quiet_hurt > 0.0:\n\t\t\t_take_hurt(quiet_hurt)\n"
		+ "\t\treturn\n"
		# The sim's own work, priced whole: `_sim.step` is never called, and the 20 Hz tick layer is
		# still driven at its real cadence by the clock this holds, because the sim that would have
		# advanced `get_tick_count()` is the thing being removed. Everything else in the body -- the
		# layer, the position write, the frame itself -- is baseline's.
		+ "\tif skip_step:\n"
		+ "\t\tfed_total += delta\n"
		+ "\t\tvar due := int(fed_total / 0.05) - layer_ticks\n"
		+ "\t\tif due > 0:\n"
		+ "\t\t\tlayer_ticks += due\n"
		+ "\t\t\t_advance_ticks(due)\n"
		+ "\t\t\t_steer()\n"
		+ "\t\t_drawn_prev = _drawn_cur\n"
		+ "\t\treturn\n"
		# The pump: `_sim.step` called only on the frames its own tick falls on, with exactly the time
		# it has not been given yet. 0.05 s is the sim's tick (20 Hz), not the frame's delta, and
		# `fed_total - pumps * 0.05` is the deficit the sim's OWN accumulator would be holding, so
		# each pump hands it just enough for one tick and no more -- the sim runs the same number of
		# ticks from a third of the calls, which is what pins the CALL and leaves the work alone.
		# A first cut fed the accumulated delta and ignored that leftover: it ran an extra tick per
		# pump and read WORSE than baseline (2.10 and 2.14 against 1.75 and 1.60), which is the
		# double tick, not overhead.
		+ "\tif pump_on_tick:\n"
		+ "\t\tfed_total += delta\n"
		+ "\t\tif fed_total - float(pumps) * 0.05 < 0.05:\n"
		+ "\t\t\t_drawn_prev = _drawn_cur\n"
		+ "\t\t\treturn\n"
		+ "\t\tvar elapsed := fed_total - float(pumps) * 0.05\n"
		+ "\t\tpumps += 1\n"
		+ "\t\tvar pumped_now := int(_sim.get_tick_count())\n"
		+ "\t\tvar pumped_ticks := pumped_now - _last_ticks\n"
		+ "\t\t_last_ticks = pumped_now\n"
		+ "\t\tif pumped_ticks > 0:\n"
		+ "\t\t\t_advance_ticks(pumped_ticks)\n"
		+ "\t\t\t_steer()\n"
		+ "\t\t_sim.step(elapsed, _wish, _jump, false, false, _yaw, get_speed_multiplier())\n"
		+ "\t\t_jump = false\n"
		+ "\t\t_drawn_prev = _drawn_cur\n"
		+ "\t\t_drawn_cur = _sim.get_position()\n"
		+ "\t\tif not skip_position:\n\t\t\tglobal_position = _drawn_cur\n"
		+ "\t\tvar pumped_hurt: float = float(_sim.consume_damage())\n"
		+ "\t\tif pumped_hurt > 0.0:\n\t\t\t_take_hurt(pumped_hurt)\n"
		+ "\t\treturn\n"
		+ "\tvar now := int(_sim.get_tick_count())\n"
		+ "\tvar ticks := now - _last_ticks\n"
		+ "\t_last_ticks = now\n"
		+ "\tif ticks > 0:\n"
		+ "\t\tif not skip_ticks:\n\t\t\t_advance_ticks(ticks)\n"
		+ "\t\t_steer()\n"
		+ "\t_sim.step(delta, _wish, _jump, false, false, _yaw, get_speed_multiplier())\n"
		+ "\t_jump = false\n"
		+ "\t_drawn_prev = _drawn_cur\n"
		+ "\t_drawn_cur = _sim.get_position()\n"
		+ "\tif not skip_position:\n\t\tglobal_position = _drawn_cur\n"
		+ "\tvar hurt: float = float(_sim.consume_damage())\n"
		+ "\tif hurt > 0.0:\n\t\t_take_hurt(hurt)\n"
		+ "\tif tick_prof:\n"
		+ "\t\ttprof[\"frame_us\"] = int(tprof.get(\"frame_us\", 0)) + (Time.get_ticks_usec() - tf)\n"
		+ "\t\ttprof[\"frames\"] = int(tprof.get(\"frames\", 0)) + 1\n\n"
		# The shared pass, in `push_tick`'s own shape: whoever gets to a tick first resolves it and
		# the rest read it. Nothing here is per-body state -- the distance test still is.
		+ "func _poll_refresh() -> void:\n"
		+ "\tvar tick_now := int(_sim.get_tick_count())\n"
		+ "\tif int(probe_poll.get(\"tick\", -1)) == tick_now:\n\t\treturn\n"
		+ "\tprobe_poll[\"tick\"] = tick_now\n"
		+ "\tvar scene := get_tree().current_scene\n"
		+ "\tvar who: Node3D = null\n"
		+ "\tif scene != null:\n\t\twho = scene.get_node_or_null(\"Player\") as Node3D\n"
		+ "\tprobe_poll[\"player\"] = who\n"
		+ "\tprobe_poll[\"eyes\"] = Vector3.ZERO if who == null "
		+ "else who.global_position + Vector3(0.0, PLAYER_EYE_HEIGHT, 0.0)\n"
		+ "\tprobe_poll[\"items\"] = get_node_or_null(NodePath(\"/root/Main/DroppedItems\"))\n\n"
		+ "func _dropped_items() -> Node:\n"
		+ "\tif not use_poll:\n\t\treturn super()\n"
		+ "\tvar piles = probe_poll.get(\"items\")\n"
		+ "\tif piles == null or not is_instance_valid(piles):\n\t\treturn null\n"
		+ "\treturn piles as Node\n\n"
		# The gaze, from the poll's own numbers: no lookup, no eye rebuild, squared distance.
		+ "func _update_gaze(ticks: int) -> void:\n"
		+ "\tif skip_gaze:\n\t\treturn\n"
		+ "\tif not use_poll:\n"
		+ "\t\tif not tick_prof:\n\t\t\tsuper(ticks)\n\t\t\treturn\n"
		+ "\t\tvar t0 := Time.get_ticks_usec()\n"
		+ "\t\tsuper(ticks)\n"
		+ "\t\t_tprof(\"gaze\", t0)\n"
		+ "\t\treturn\n"
		+ "\tvar who = probe_poll.get(\"player\")\n"
		+ "\tif who == null or not is_instance_valid(who):\n"
		+ "\t\t_gazing = false\n\t\treturn\n"
		+ "\tvar eyes: Vector3 = probe_poll.get(\"eyes\", Vector3.ZERO)\n"
		+ "\tvar feet: Vector3 = _sim.get_tick_position()\n"
		+ "\tvar near := feet.distance_squared_to(eyes) <= LOOK_AT_RANGE * LOOK_AT_RANGE\n"
		+ "\tif _gazing:\n"
		+ "\t\t_gaze_ticks -= ticks\n"
		+ "\t\tif _gaze_ticks > 0 and near:\n\t\t\t_set_look(eyes)\n\t\t\treturn\n"
		+ "\t\t_gazing = false\n\t\treturn\n"
		+ "\tif _look_ticks <= 0 and near and randf() < LOOK_AT_CHANCE * ticks:\n"
		+ "\t\t_gazing = true\n"
		+ "\t\t_gaze_ticks = randi_range(LOOK_AT_MIN_TICKS, LOOK_AT_MAX_TICKS)\n"
		+ "\t\t_set_look(eyes)\n\n"
		+ "func _loot_look(ticks: int) -> void:\n"
		+ "\tif skip_loot:\n\t\treturn\n"
		+ "\tif not tick_prof:\n\t\tsuper(ticks)\n\t\treturn\n"
		+ "\tvar t0 := Time.get_ticks_usec()\n\tsuper(ticks)\n\t_tprof(\"loot_look\", t0)\n\n"
		+ "func _player() -> Node3D:\n"
		# The shared pass answers it outright.
		+ "\tif not use_poll:\n\t\treturn super()\n"
		+ "\tvar who = probe_poll.get(\"player\")\n"
		+ "\tif who == null or not is_instance_valid(who):\n\t\treturn null\n"
		+ "\treturn who as Node3D\n\n"
		+ "func _expire_plan(now: int) -> void:\n"
		+ "\tif skip_plan:\n\t\treturn\n"
		+ "\tif not tick_prof:\n\t\tsuper(now)\n\t\treturn\n"
		+ "\tvar t0 := Time.get_ticks_usec()\n\tsuper(now)\n\t_tprof(\"expire\", t0)\n\n"
		+ "func _player_far() -> bool:\n"
		+ "\tif probe_player == null or not is_instance_valid(probe_player):\n"
		+ "\t\treturn false\n"
		+ "\tvar reach := sleep_radius * sleep_radius\n"
		+ "\treturn global_position.distance_squared_to(probe_player.global_position) > reach\n\n"
		# True when the frame is the policy's and the body's own frame must not run.
		+ "func _sleep_pass(delta: float) -> bool:\n"
		+ "\tif not sleep_when_idle:\n\t\treturn false\n"
		+ "\tif not _route.is_empty() or int(_job) != 0 or _enemy != null or not _player_far():\n"
		+ "\t\tsleep_total = 0.0\n\t\tsleep_window = 0.0\n\t\treturn false\n"
		+ "\tif sleep_policy == 1:\n"
		+ "\t\tsleep_total += delta\n"
		+ "\t\tif sleep_total < 1.0:\n\t\t\t_park()\n\t\t\treturn true\n"
		+ "\t\tsleep_total = 0.0\n\t\tsleep_pumps += 1\n"
		# One tick a second, not a second of ticks bundled into one call: Paper's entity really is
		# ticked twenty times less, so it moves at a twentieth of its speed. Handing the sim the
		# whole second would run the same twenty ticks and save nothing (that is `idle 10 hz`).
		+ "\t\tvar t0 := Time.get_ticks_usec()\n"
		+ "\t\t_advance_ticks(1)\n"
		+ "\t\tvar t1 := Time.get_ticks_usec()\n"
		+ "\t\t_steer()\n"
		+ "\t\tvar t2 := Time.get_ticks_usec()\n"
		+ "\t\t_sim.step(0.05, _wish, _jump, false, false, _yaw, get_speed_multiplier())\n"
		+ "\t\tvar t3 := Time.get_ticks_usec()\n"
		+ "\t\tpump_adv_us += t1 - t0\n"
		+ "\t\tpump_steer_us += t2 - t1\n"
		+ "\t\tpump_step_us += t3 - t2\n"
		+ "\t\t_jump = false\n"
		+ "\t\t_last_ticks = int(_sim.get_tick_count())\n"
		+ "\t\t_drawn_prev = _drawn_cur\n"
		+ "\t\t_drawn_cur = _sim.get_position()\n"
		+ "\t\tglobal_position = _drawn_cur\n"
		+ "\t\t_drain_hurt()\n\t\treturn true\n"
		+ "\tif sleep_policy == 2:\n"
		+ "\t\tsleep_total += delta\n"
		+ "\t\tif sleep_window <= 0.0:\n"
		+ "\t\t\tif sleep_total < 20.0 or not _gate_allows():\n"
		+ "\t\t\t\t_park()\n\t\t\t\treturn true\n"
		+ "\t\t\tsleep_window = 5.0\n\t\t\tsleep_total = 0.0\n"
		+ "\t\tsleep_window -= delta\n"
		+ "\t\t_drain_hurt()\n\t\treturn false\n"
		+ "\t_park()\n\treturn true\n\n"
		+ "func _park() -> void:\n"
		+ "\tsleep_parks += 1\n"
		+ "\t_drain_hurt()\n\t_drawn_prev = _drawn_cur\n\n"
		+ "func _drain_hurt() -> void:\n"
		+ "\tvar slept_hurt: float = float(_sim.consume_damage())\n"
		+ "\tif slept_hurt > 0.0:\n\t\t_take_hurt(slept_hurt)\n\n"
		# Paper's `wake-up-inactive.max-per-tick` (8): without it a whole crowd wakes on the same
		# frame every twenty seconds and spikes, which is the thing the cap exists to stop.
		+ "func _gate_allows() -> bool:\n"
		+ "\tif probe_gate.is_empty():\n\t\treturn true\n"
		+ "\tvar frame_now := Engine.get_physics_frames()\n"
		+ "\tif int(probe_gate.get(\"frame\", -1)) != frame_now:\n"
		+ "\t\tprobe_gate[\"frame\"] = frame_now\n\t\tprobe_gate[\"count\"] = 0\n"
		+ "\tif int(probe_gate[\"count\"]) >= 8:\n\t\treturn false\n"
		+ "\tprobe_gate[\"count\"] = int(probe_gate[\"count\"]) + 1\n"
		+ "\treturn true\n\n"
		+ "func _steer() -> void:\n"
		+ "\tif skip_steer:\n\t\t_wish = Vector3.ZERO\n\t\treturn\n"
		+ "\tsuper()\n\n"
		+ "func _process(delta: float) -> void:\n"
		+ "\tif skip_position:\n\t\treturn\n"
		+ "\tsuper(delta)\n")
	if derived.reload() != OK:
		print("PROBE FAIL: could not derive a switched goblin from %s" % base.resource_path)
		ok = false
		return null
	return derived


## A sleeping crowd has to come back, and coming back is the whole risk of the arm: give every body
## a route and prove the ones that were parked move again and that their sims tick. Fails the probe
## rather than printing quietly, because a goblin that never wakes is a frozen goblin in the game.
func _wake_check(bodies: Array[Node3D], player: Node3D, origin: Vector3) -> void:
	# Wake them the way the game does first: the player comes near. That path is one of the arm's
	# four wake conditions and it needs no planner, so the crowd is awake before anything is asked.
	var stood := player.global_position
	if player.has_method("teleport_to"):
		player.call("teleport_to", origin + Vector3(0.0, 0.0, 5.0))
	await _seconds(0.5)
	var before: Array[Vector3] = []
	var ticks_before := 0
	for body in bodies:
		before.append(body.global_position)
		var sim: Object = body.get("_sim")
		if sim != null:
			ticks_before += int(sim.call("get_tick_count"))
	# The crowd was spawned with its wander silenced (`_prepare`'s `sim` state pins `_idle_ticks`),
	# so a body that wakes is awake and deciding nothing -- which would read as "the wake is broken"
	# when it is this check that pinned it. Unpin, and ask each body for a route too: a job and a
	# stroll are the two ways a goblin starts walking on its own.
	var asked := 0
	for body in bodies:
		body.set("_idle_ticks", 0)
		if int(body.call("walk_to", player.global_position)) != 0:
			asked += 1
	await _seconds(6.0)
	var pathing := 0
	for body in bodies:
		if is_instance_valid(body):
			if int(body.get("_job")) != 0 or not (body.get("_route") as Array).is_empty():
				pathing += 1
	var moved := 0
	var total := 0.0
	var ticks_after := 0
	for i in bodies.size():
		var body := bodies[i]
		if not is_instance_valid(body):
			continue
		var stepped := body.global_position - before[i]
		var flat := Vector2(stepped.x, stepped.z).length()
		total += flat
		if flat > 0.25:
			moved += 1
		var sim: Object = body.get("_sim")
		if sim != null:
			ticks_after += int(sim.call("get_tick_count"))
	var ticks := ticks_after - ticks_before
	var mean := total / float(maxi(bodies.size(), 1))
	# What a wake has to prove: the sims run again, at least one body walks, and at least one is
	# asking for or walking a route. Demanding every body move would be a check on the stroll roll,
	# not on the wake.
	var still_parked := 0
	for body in bodies:
		if is_instance_valid(body) and body.get("_asleep") == true:
			still_parked += 1
	var passed := ticks > 0 and moved >= 1 and pathing >= 1 and still_parked == 0
	print(("PROBE wake n=%d moved=%d/%d mean_blocks=%.2f ticks=%d pathing=%d asked=%d "
		+ "still_parked=%d %s")
		% [bodies.size(), moved, bodies.size(), mean, ticks, pathing, asked, still_parked,
			"PASS" if passed else "FAIL"])
	if not passed:
		ok = false


func _prepare(bodies: Array[Node3D], player: Node3D, scenario: String) -> void:
	for body in bodies:
		var node := body as Node3D
		if node == null:
			continue
		if scenario == "render":
			node.set_physics_process(false)
			continue
		if scenario == "wander":
			# Nothing is pinned: the wake clock rolls, so the crowd strolls, looks about and
			# re-plans on its own terms -- the state a hundred spawned goblins are actually in.
			node.set_physics_process(true)
			if node.has_method("_give_up"):
				node.call("_give_up")
			continue
		node.set_physics_process(true)
		# No wander for the three scenarios that measure something other than the wander.
		node.set("_idle_ticks", SILENCED_IDLE)
		if scenario != "chase" and scenario != "moving chase":
			if node.has_method("_give_up"):
				node.call("_give_up")
			continue
		if node.has_method("take_anger"):
			node.call("take_anger", player)


## `--support`: a PARKED crowd whose floor is taken away. Every body has to notice through its own
## support probe, wake (inside one probe period plus a frame), fall, and land -- the failure mode
## sleep introduced is precisely that a body nobody is stepping is not collided, so nothing else
## would ever tell it the ground left.
func _run_support() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var scene: PackedScene = load("res://Main.tscn")
	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	if scene == null or mesh == null or body_script == null or model_script == null:
		print("PROBE FAIL: Main.tscn or a goblin asset did not load")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	var cm := main.get_node_or_null("ChunkManager")
	if player == null or cm == null:
		print("PROBE FAIL: Main.tscn has no Player / ChunkManager")
		quit(1)
		return
	for child in main.get_children():
		if child is CanvasLayer:
			child.visible = false
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	await _settle_world(cm, 90.0)
	await _seconds(1.0)
	var feet := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if feet == Vector3.INF:
		print("PROBE FAIL: no ground for the crowd's area")
		quit(1)
		return
	var count: int = counts[0] if not counts.is_empty() else 12
	var bodies := _spawn_grid(cm, main, feet, count, mesh, body_script, model_script)
	await _seconds(1.5)
	await _settle_world(cm, 30.0)
	# Parking needs nothing to do for `SLEEP_WAKE_EVERY` (20 s) and then survives a 5 s wake window of
	# its own, and a crowd reaches that at slightly different moments, so wait for the whole crowd
	# instead of for a fixed time -- a body that is not parked is not what this mode is about.
	var waited_park := 0.0
	var parked := 0
	while waited_park < 90.0:
		parked = 0
		for body in bodies:
			if bool(body.get("_asleep")):
				parked += 1
		if parked == bodies.size():
			break
		await process_frame
		waited_park += 0.016
	var start: Dictionary = {}
	for body in bodies:
		start[body] = body.global_position.y
		if no_support:
			# An hour of probe delay is "the probe does not run": the body has only its 20 s window.
			body.set("_sleep_support", 3600.0)
	# The floor under each body, gone. A 3x3 at its own level, not a single cell: a body is 0.6 wide
	# and the grid is packed, so with one block removed its feet still rest on the neighbours'.
	var removed := 0
	var gone: Dictionary = {}
	for body in bodies:
		var at := body.global_position
		var cell := Vector3i(floori(at.x), floori(at.y) - 1, floori(at.z))
		for dx in range(-1, 2):
			for dz in range(-1, 2):
				var here := Vector3i(cell.x + dx, cell.y, cell.z + dz)
				if gone.has(here):
					continue
				if cm.get_block(here.x, here.y, here.z) != 0:
					cm.set_block(here.x, here.y, here.z, 0)
					removed += 1
				gone[here] = true
	if no_support:
		# The control: nothing but the 20 s window can wake these, so two seconds later every one of
		# them is still hanging over the hole.
		var t_off := Time.get_ticks_usec()
		while float(Time.get_ticks_usec() - t_off) / 1_000_000.0 < 2.0:
			await process_frame
		var still := 0
		for body in bodies:
			if bool(body.get("_asleep")):
				still += 1
		print("PROBE support-off n=%d parked=%d removed=%d still_parked=%d %s"
			% [bodies.size(), parked, removed, still, "PASS" if still == parked else "FAIL"])
		quit(0)
		return
	# From the removal, every parked body is on its own clock. The support probe runs every
	# `SLEEP_SUPPORT_EVERY` (0.5 s), staggered when the body parked, so the last wake has to land
	# inside that period plus a frame -- nowhere near the 20 s window it used to wait for.
	var t0 := Time.get_ticks_usec()
	var woke: Dictionary = {}
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < 4.0:
		var now := float(Time.get_ticks_usec() - t0) / 1_000_000.0
		for body in bodies:
			if not woke.has(body) and not bool(body.get("_asleep")):
				woke[body] = now
		if woke.size() == parked:
			break
		await process_frame
	var first_wake := 999.0
	var last_wake := 0.0
	for body in woke:
		first_wake = minf(first_wake, float(woke[body]))
		last_wake = maxf(last_wake, float(woke[body]))
	# And then the fall has to happen and finish: the sim's own steps, so the ground contact is the
	# body's own `is_on_ground` rather than anything this probe inferred.
	var t1 := Time.get_ticks_usec()
	var landed := 0
	while float(Time.get_ticks_usec() - t1) / 1_000_000.0 < 8.0:
		landed = 0
		for body in bodies:
			var sim = body.get("_sim")
			if sim == null or bool(sim.call("is_on_ground")):
				landed += 1
		if landed == bodies.size():
			break
		await process_frame
	var settled := float(Time.get_ticks_usec() - t1) / 1_000_000.0
	var fell := 0.0
	var fell_all := 0
	for body in bodies:
		var drop := float(start[body]) - body.global_position.y
		fell = maxf(fell, drop)
		if drop >= 0.5:
			fell_all += 1
	# A body that lands with nobody near is PARKED AGAIN by the same policy that parked it before
	# (nothing to do, on the ground, player far), so the end state is asleep: what has to hold is
	# that every parked body woke and fell, not that it stayed awake.
	var reparked := 0
	for body in bodies:
		if bool(body.get("_asleep")):
			reparked += 1
	var pass_ok := (parked == bodies.size() and woke.size() == parked
		and fell_all == parked and landed == bodies.size()
		and fell >= 0.5 and first_wake < 0.6 and last_wake < 1.2)
	print(("PROBE support n=%d parked=%d removed=%d woke=%d first_wake=%.2fs last_wake=%.2fs "
		+ "landed=%d after=%.2fs fell=%.2f fell_all=%d reparked=%d %s")
		% [bodies.size(), parked, removed, woke.size(), first_wake, last_wake, landed, settled,
			fell, fell_all, reparked, "PASS" if pass_ok else "FAIL"])
	quit(0)

## `-- --tiers`: the policy's own readings at two ranges, on the GAME's script. The player is moved
## to a set distance from a spawned crowd, the crowd is left idle long enough to park, and the
## physics and the asleep count are sampled over a window -- so the near reading is the glimpse tier
## and the far one the frozen tier (`goblin.gd`'s `SLEEP_FREEZE_RADIUS`).
## A wall clock around one physics tick's script callbacks. `TIME_PHYSICS_PROCESS` -- the F3 row --
## read 2090 us on a tick whose bodies' own clocks totalled 690 and whose world, with no goblins,
## reads 20; this times the same tick with a clock rather than a monitor. A node at the far negative
## priority marks the tick's start and one at the far positive the end, so everything in between --
## the bodies, the player, the crowd's own nodes, the engine's dispatch -- is inside the difference.
## Priority rather than tree order, because order is a property of who was added first and this
## probe spawns its crowd after the scene is up.
class TickClock extends Node:
	var start_us := 0

	func _ready() -> void:
		process_physics_priority = -2000

	func _physics_process(_delta: float) -> void:
		start_us = Time.get_ticks_usec()


class TickEnd extends Node:
	var clock: TickClock
	var total_us := 0
	var ticks := 0

	func _ready() -> void:
		process_physics_priority = 2000

	func _physics_process(_delta: float) -> void:
		if clock != null and clock.start_us > 0:
			total_us += Time.get_ticks_usec() - clock.start_us
			ticks += 1


## The two marker nodes, returned as `[clock, end]`; reset `end` before a window.
func _tick_clock() -> Array:
	var clock := TickClock.new()
	clock.name = "TickClock"
	var finish := TickEnd.new()
	finish.name = "TickEnd"
	finish.clock = clock
	root.add_child(clock)
	root.add_child(finish)
	return [clock, finish]


## The frame a parked body first shows speed above the parking guard's own threshold, and what the
## crowd thinks of it: a body in `_parked` that gains speed is a push reaching it anyway, and one
## that is not in `_parked` is a body the crowd was never told about.
func _trace_slip(bodies: Array, crowd: Node, player: Node3D, body_script: Script) -> void:
	var limit := float(body_script.get_script_constant_map().get("SLEEP_STILL_SPEED", 0.1))
	for i in bodies.size():
		var body = bodies[i]
		if not is_instance_valid(body):
			continue
		if not bool(body.get("_asleep")):
			_slip_was_asleep.erase(i)
			_slip_prev.erase(i)
			continue
		var sim = body.get("_sim")
		if sim == null:
			continue
		var speed := float(sim.call("get_velocity").length())
		var prev := float(_slip_prev.get(i, 0.0))
		var was := bool(_slip_was_asleep.get(i, false))
		_slip_prev[i] = speed
		_slip_was_asleep[i] = true
		# Parked WITH speed is a different bug from gaining it while parked: the first is the guard
		# or the ordering around it, the second is something still writing a parked body's velocity.
		if not was and speed > limit + 0.01:
			print("PROBE slip body=%d PARKED_WITH speed=%.2f in_parked=%s asleep_count=%d" % [
				i, speed, str((crowd.get("_parked") as Dictionary).has(sim)) if crowd != null else "?",
				int(crowd.get("asleep_count")) if crowd != null else -1])
			continue
		if speed <= limit + 0.01 or prev > limit + 0.01:
			continue
		var parked_set: Dictionary = crowd.get("_parked") if crowd != null else {}
		print("PROBE slip body=%d speed=%.2f->%.2f in_parked=%s asleep_count=%d dist=%.1f" % [
			i, prev, speed, str(parked_set.has(sim)),
			int(crowd.get("asleep_count")) if crowd != null else -1,
			(body as Node3D).global_position.distance_to(player.global_position)])


## One line per CHANGE in a body's head state: asleep, the look flag and its hold, the body's yaw
## and the yaw it is turning to, and the head part's own local pitch and yaw. Printed on change so a
## 30 s window is a list of the transitions rather than 1,800 identical rows.
func _trace_head(body: Node) -> void:
	if not is_instance_valid(body):
		return
	var state := {
		"asleep": bool(body.get("_asleep")),
		"looking": bool(body.get("_looking")),
		"look_ticks": int(body.get("_look_ticks")),
		"gazing": bool(body.get("_gazing")),
		"yaw": snappedf(float(body.get("_yaw")), 0.001),
		"yaw_target": snappedf(float(body.get("_yaw_target")), 0.001),
	}
	var model := body.get_node_or_null("Model")
	# The model keeps its own head part (`_head`), set up at load; a probe cannot know the rig's
	# node name, so it asks the model rather than the tree.
	var head: Node = model.get("_head") if model != null else null
	if head is Node3D:
		state["head_yaw"] = snappedf((head as Node3D).rotation.y, 0.001)
		state["head_pitch"] = snappedf((head as Node3D).rotation.x, 0.001)
	if state == _head_last:
		return
	_head_last = state
	var look: Variant = body.get("_look_point")
	print("PROBE head t=%.2f asleep=%s looking=%s ticks=%d gazing=%s yaw=%.2f->%.2f head=%.2f/%.2f look=%s" % [
		Time.get_ticks_msec() / 1000.0, str(state["asleep"]), str(state["looking"]),
		int(state["look_ticks"]), str(state["gazing"]), float(state["yaw"]),
		float(state["yaw_target"]),
		float(state.get("head_yaw", 0.0)), float(state.get("head_pitch", 0.0)),
		str(look) if look is Vector3 else "-"])


## One shove, fired from the far end of the physics order -- before every body's own
## `_physics_process` -- so a hit lands on the frame the body is due to park itself.
class ShoveOnce extends Node:
	var target: Node = null
	var attacker := Vector3.ZERO
	var fired := false

	func _ready() -> void:
		process_physics_priority = -1500

	func _physics_process(_delta: float) -> void:
		if fired or target == null or not is_instance_valid(target):
			return
		fired = true
		target.call("apply_knockback", attacker)


## `-- --shove`: whether a hit survives parking now that `_set_asleep` clears the body's velocity.
##
## Three cases, because they are different bugs. A: a parked body is hit from within the aggro range,
## which is what a punch is. B: a body is hit on the very frame it is due to park, which is the frame
## the clearing runs on -- the shove is fired from a node at the far negative end of the physics
## order so it is in place before the body decides. C: a parked body is hit from OUTSIDE
## `AGGRO_RANGE`, where the anger is not taken -- a shove nobody names an enemy for, which used to
## land on a parked body and sit there for the whole sleep. All three check that the body ends up
## awake and that its velocity is the shove's rather than zero.
func _run_shove() -> void:
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	var main: Node = boot["main"]
	var player: Node3D = boot["player"]
	var cm: Node = boot["cm"]
	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	var spot := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if spot == Vector3.INF:
		print("PROBE FAIL: no ground for the crowd")
		quit(1)
		return
	var bodies := _spawn_grid(cm, main, spot, 6, mesh, body_script, model_script)
	if bodies.size() < 4:
		print("PROBE FAIL: fewer than four bodies")
		quit(1)
		return
	await _seconds(1.0)
	# The crowd parks itself out of range of the player, which is what lets it: `_sleep_parked` needs
	# the distance past the awake line. The punch then comes from beside them, so it is a punch an
	# enemy is made of -- the arrangement a hit at close quarters is actually thrown in.
	var far := _surface(cm, spot + Vector3(60.0, 0.0, 0.0))
	if far != Vector3.INF and player.has_method("teleport_to"):
		player.call("teleport_to", far + Vector3(0.0, 0.5, 0.0))
	await _seconds(0.5)
	# On the ground first: the support probe wakes anything that is still falling, so a park forced
	# on a body that is dropping lasts one frame and the punches below would have nothing to land on.
	var settled := 0.0
	while settled < 6.0:
		var all_down := true
		for body in bodies:
			var sim: Object = body.get("_sim")
			if sim != null and not bool(sim.call("is_on_ground")):
				all_down = false
				break
		if all_down:
			break
		await process_frame
		settled += 0.016
	for body in bodies:
		body.set("_route", [])
		body.set("_job", 0)
		body.set("_enemy", null)
		body.set("_sleep_window", 0.0)
		body.call("_set_asleep", true)
	await _seconds(0.2)
	var near := _surface(cm, spot + Vector3(4.0, 0.0, 0.0))
	var parked := 0
	for body in bodies:
		if is_instance_valid(body) and bool(body.get("_asleep")):
			parked += 1
	if near != Vector3.INF and player.has_method("teleport_to"):
		player.call("teleport_to", near + Vector3(0.0, 0.5, 0.0))
	if parked == 0:
		for body in bodies:
			print("PROBE shove A why body asleep=%s support=%s grounded=%s" % [
				str(bool(body.get("_asleep"))), str(float(body.get("_sleep_support"))),
				str(bool((body.get("_sim") as Object).call("is_on_ground")))])
	# --- A: parked bodies, punched, over and over ------------------------------
	# Each hit is recorded with the state one frame after it, so a shove that parking cleared shows
	# up as `stalled` (asleep, no movement) rather than as a body that simply woke for its own
	# reasons.
	var hits := 0
	var woke := 0
	var stalled := 0
	var moved_min := 999.0
	for round in bodies.size():
		# Parked on the spot, then punched on the same frame: the player standing close wakes the rest
		# of the crowd, so a body left to park itself is gone by the next round. This is the state the
		# clearing runs in, and the hit is the frame it must survive.
		var pick: Node = bodies[round]
		if not is_instance_valid(pick):
			continue
		pick.set("_route", [])
		pick.set("_job", 0)
		pick.set("_enemy", null)
		pick.set("_sleep_window", 0.0)
		pick.call("_set_asleep", true)
		if not bool(pick.get("_asleep")):
			parked = maxi(parked - 1, 0)
			continue
		var start: Vector3 = (pick as Node3D).global_position
		pick.call("apply_knockback", player.global_position)
		hits += 1
		var speed_after := float((pick.get("_sim") as Object).call("get_velocity").length())
		var woke_here := false
		for i in 4:
			await process_frame
			if not bool(pick.get("_asleep")):
				woke_here = true
				break
		await _seconds(0.5)
		var moved := (pick as Node3D).global_position.distance_to(start)
		if woke_here:
			woke += 1
		if not woke_here and moved < 0.3:
			stalled += 1
		if speed_after > 0.1:
			moved_min = minf(moved_min, moved)
		await _seconds(0.4)
	print("PROBE shove A parked=%d hits=%d woke=%d stalled=%d moved_at_least=%.2f %s" % [
		parked, hits, woke, stalled, 0.0 if moved_min == 999.0 else moved_min,
		"PASS" if (hits >= 4 and woke == hits and stalled == 0) else "FAIL"])
	# --- B: the worst ordering, on purpose --------------------------------------
	# A shove and then, in the SAME frame, the park that would clear it: this is the composition the
	# guard is supposed to make impossible, done directly. If the shove survives here the ordering
	# cannot swallow it wherever the policy would have ordered the two.
	var worst: Node = null
	for body in bodies:
		if is_instance_valid(body) and not bool(body.get("_asleep")):
			worst = body
			break
	if worst == null:
		worst = bodies[0]
	var worst_start: Vector3 = (worst as Node3D).global_position
	worst.call("apply_knockback", player.global_position)
	var worst_speed := float((worst.get("_sim") as Object).call("get_velocity").length())
	worst.call("_set_asleep", true)
	var parked_with := float((worst.get("_sim") as Object).call("get_velocity").length())
	var woke_b := false
	for i in 8:
		await process_frame
		if not bool(worst.get("_asleep")):
			woke_b = true
			break
	await _seconds(0.6)
	var worst_moved := (worst as Node3D).global_position.distance_to(worst_start)
	print("PROBE shove B shove=%.2f parked_with=%.2f woke=%s moved=%.2f %s" % [
		worst_speed, parked_with, str(woke_b), worst_moved,
		"PASS" if (worst_speed > 0.1 and woke_b and worst_moved >= 0.3) else "FAIL"])
	# --- C: a hit from beyond AGGRO_RANGE --------------------------------------
	# The anger is ranged (`apply_knockback` takes the player as `_enemy` only inside `AGGRO_RANGE`);
	# the WAKE must not be. A parked body runs no sim step, so a shove from out there is a velocity
	# nothing integrates: it stands still with the knockback on it for as long as it stays parked.
	# The player is moved out past the range AND past `SLEEP_FREEZE_RADIUS` (95 against 72), because
	# inside the freeze radius a parked body still gets a glimpse window every 20 s and a window
	# spends the shove -- out here there is none, so "parked with a shove on it" is for good. The hit
	# is thrown from the player's own far position, the shape the game's call has.
	var far_hit := _surface(cm, spot + Vector3(95.0, 0.0, 0.0))
	var far_body: Node = null
	for body in bodies:
		if is_instance_valid(body) and body != worst \
				and float(body.get("_health")) > 0.0:
			far_body = body
			break
	if far_body == null:
		far_body = bodies[0]
	if far_hit != Vector3.INF and player.has_method("teleport_to"):
		player.call("teleport_to", far_hit + Vector3(0.0, 0.5, 0.0))
	await _seconds(0.4)
	# Grounded first: a forced park on a body the support probe is about to find in the air is undone
	# within half a second, and then the body that moves is one woken by its own fall, not by the hit.
	var settled_c := 0.0
	while settled_c < 6.0:
		var sim_c: Object = far_body.get("_sim")
		if sim_c != null and bool(sim_c.call("is_on_ground")):
			break
		await process_frame
		settled_c += 0.016
	far_body.set("_route", [])
	far_body.set("_job", 0)
	far_body.set("_enemy", null)
	far_body.set("_sleep_window", 0.0)
	far_body.call("_set_asleep", true)
	var far_start: Vector3 = (far_body as Node3D).global_position
	var far_gap: float = player.global_position.distance_to(far_start)
	far_body.call("apply_knockback", player.global_position)
	var far_shove := float((far_body.get("_sim") as Object).call("get_velocity").length())
	var far_enemy: bool = far_body.get("_enemy") != null
	# Twelve frames: the parked check is throttled to `SLEEP_CHECK_EVERY` (0.1 s), so a wake that is
	# not this frame's is the next check's and no later. Sampled for longer and a body woken by its
	# own business afterwards would read as this hit landing.
	var woke_c := false
	for i in 12:
		await process_frame
		if not bool(far_body.get("_asleep")):
			woke_c = true
			break
	await _seconds(0.6)
	var far_moved := (far_body as Node3D).global_position.distance_to(far_start)
	print("PROBE shove C dist=%.1f enemy=%s shove=%.2f woke=%s moved=%.2f %s" % [
		far_gap, str(far_enemy), far_shove, str(woke_c), far_moved,
		"PASS" if (far_gap > 16.0 and far_gap > 72.0 and not far_enemy and far_shove > 0.1
			and woke_c and far_moved >= 0.3) else "FAIL"])
	quit(0)


## `-- --wake`: how long a PARKED body takes to notice the player has come inside its line. A parked
## body runs its world queries at `SLEEP_CHECK_EVERY` (0.1 s), so the delay is bounded by that and
## this is the measurement that says whether the bound is felt. The crowd is parked past the line,
## the player is teleported to `--at=` blocks from the crowd's centre, and every body that was asleep
## at that instant is timed to the frame it is awake. `--n=` is under the sleep budget on purpose:
## with twenty bodies all twenty are the budget's nearest, so nothing stays parked for being
## outranked.
func _run_wake() -> void:
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	var main: Node = boot["main"]
	var player: Node3D = boot["player"]
	var cm: Node = boot["cm"]
	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	var near_at: float = tier_distances[0] if not tier_distances.is_empty() else 4.0
	var count: int = counts[0] if not counts.is_empty() else 20
	var spot := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if spot == Vector3.INF:
		print("PROBE FAIL: no ground for the crowd")
		quit(1)
		return
	var bodies := _spawn_grid(cm, main, spot, count, mesh, body_script, model_script)
	await _seconds(1.5)
	await _settle_world(cm, 30.0)
	# Out past the line and inside the freeze radius, so they park and stay parked until the player
	# moves: 46 blocks is past SLEEP_RADIUS and short of SLEEP_FREEZE_RADIUS's 72.
	var far := _surface(cm, spot + Vector3(46.0, 0.0, 0.0))
	if far != Vector3.INF and player.has_method("teleport_to"):
		player.call("teleport_to", far + Vector3(0.0, 0.5, 0.0))
	var parked := 0
	var waited := 0.0
	while waited < 60.0:
		parked = 0
		for body in bodies:
			if is_instance_valid(body):
				# A body with a route never parks; a crowd left alone strolls.
				if not bool(body.get("_asleep")):
					body.set("_route", [])
					body.set("_job", 0)
					body.set("_enemy", null)
				if bool(body.get("_asleep")):
					parked += 1
		if parked == bodies.size():
			break
		await process_frame
		waited += 0.016
	if parked == 0:
		print("PROBE FAIL: nothing parked, so there is no wake to time")
		quit(1)
		return
	var asleep_at: Array[Node] = []
	for body in bodies:
		if is_instance_valid(body) and bool(body.get("_asleep")):
			asleep_at.append(body)
	var near := _surface(cm, spot + Vector3(near_at, 0.0, 0.0))
	if near == Vector3.INF:
		print("PROBE FAIL: no ground at the near spot")
		quit(1)
		return
	# Walked in rather than teleported: 0.02 blocks a frame is a sprint, and the point of walking is
	# that a body inside `SLEEP_NEAR_MARGIN` gets the frames it takes to notice before the player is
	# through the line. A teleport would measure the check period and nothing else.
	var to := near + Vector3(0.0, 0.5, 0.0)
	var from: Vector3 = player.global_position
	var crossed: Dictionary = {}
	var woke: Dictionary = {}
	var step := 0.02
	var t0 := Time.get_ticks_usec()
	var limit := t0 + 20_000_000
	while Time.get_ticks_usec() < limit:
		if from.distance_to(to) > step:
			from = from.move_toward(to, step)
			if player.has_method("teleport_to"):
				player.call("teleport_to", from)
		await process_frame
		var now := float(Time.get_ticks_usec() - t0) / 1000.0
		for body in asleep_at:
			if not is_instance_valid(body) or woke.has(body.get_instance_id()):
				continue
			# The body's OWN line, budget included: that is the distance the check compares against.
			var line: float = float(body.call("_sleep_awake_distance"))
			var d: float = (body as Node3D).global_position.distance_to(player.global_position)
			if not crossed.has(body.get_instance_id()) and d <= line:
				crossed[body.get_instance_id()] = now
			if not bool(body.get("_asleep")):
				woke[body.get_instance_id()] = now
		if woke.size() == asleep_at.size() and from.distance_to(to) <= step:
			break
	var total := 0.0
	var lo := 1e9
	var hi := 0.0
	var timed := 0
	var buckets := [0, 0, 0, 0, 0, 0, 0, 0]
	for id in woke:
		if not crossed.has(id):
			continue
		var ms := float(woke[id]) - float(crossed[id])
		timed += 1
		total += ms
		lo = minf(lo, ms)
		hi = maxf(hi, ms)
		buckets[mini(int(ms / 25.0), buckets.size() - 1)] += 1
	print("PROBE wake n=%d parked=%d woke=%d crossed=%d late=%d min_ms=%.1f mean_ms=%.1f max_ms=%.1f check_every=%.2f margin=%.1f buckets25ms=%s" % [
		bodies.size(), asleep_at.size(), woke.size(), crossed.size(),
		woke.size() - timed, lo, total / maxf(float(timed), 1.0), hi,
		float(body_script.get_script_constant_map().get("SLEEP_CHECK_EVERY", -1.0)),
		float(body_script.get_script_constant_map().get("SLEEP_NEAR_MARGIN", -1.0)), str(buckets)])
	quit(0)



## The world both clock modes run in: `Main.tscn` up, its player standing, its streamer finished.
## Returns `{main, player, cm, crowd}` (the crowd is null in a world that has none), or an empty
## dictionary for a scene that is not there -- the caller quits.
func _boot_main() -> Dictionary:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE FAIL: Main.tscn did not load")
		return {}
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	var cm := main.get_node_or_null("ChunkManager")
	if player == null or cm == null:
		print("PROBE FAIL: Main.tscn has no Player / ChunkManager")
		return {}
	for child in main.get_children():
		if child is CanvasLayer:
			child.visible = false
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	await _settle_world(cm, 90.0)
	await _seconds(1.0)
	if native_sleep_arg:
		var sleep_crowd: Node = main.get_node_or_null("MobCrowd")
		if sleep_crowd != null:
			sleep_crowd.set("native_sleep", true)
	return {"main": main, "player": player, "cm": cm,
		"crowd": main.get_node_or_null("MobCrowd")}


## `-- --world`: what the physics step costs with NOBODY in it, in the area the tiers mode puts its
## crowd. The tiers reading left a little under a millisecond of a 1.5 ms step unexplained, and an
## empty area's 0.01 ms was no answer to it -- an area nobody has visited has no chunks loaded, so
## it has no chunk or fluid physics either, and the two readings were never comparable. This boots
## the same world, stands the player where the crowd's centre was (`--at=` moves it from there),
## lets the streamer finish twice, and times the step with only the player alive.
func _run_world() -> void:
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	var player: Node3D = boot["player"]
	var cm: Node = boot["cm"]
	var crowd_node: Node = boot["crowd"]
	if crowd_node != null:
		crowd_node.set("profiling", true)
	var clock_pair := _tick_clock()
	var finish: TickEnd = clock_pair[1]
	var spot := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if spot == Vector3.INF:
		print("PROBE FAIL: no ground where the crowd would stand")
		quit(1)
		return
	var offset: float = tier_distances[0] if not tier_distances.is_empty() else 0.0
	if player.has_method("teleport_to"):
		player.call("teleport_to", spot + Vector3(offset, 0.5, 0.0))
	await _seconds(1.0)
	# Twice: the teleport wakes the streamer, and the first settle can come back before the queue
	# refills. An install on the main thread is tens of milliseconds and is not the steady state.
	await _settle_world(cm, 90.0)
	await _seconds(3.0)
	await _settle_world(cm, 90.0)
	var physics_sum := 0.0
	var worst := 0.0
	var first_sum := 0.0
	var second_sum := 0.0
	var first_n := 0
	var second_n := 0
	var frames := 0
	finish.total_us = 0
	finish.ticks = 0
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < tier_wait:
		await process_frame
		var ms := float(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS)) * 1000.0
		var elapsed := float(Time.get_ticks_usec() - t0) / 1_000_000.0
		physics_sum += ms
		worst = maxf(worst, ms)
		# Halves, so a step that is still settling cannot be read as a steady one: a world still
		# streaming or draining fluids reads a dearer first half than second.
		if elapsed < tier_wait * 0.5:
			first_sum += ms
			first_n += 1
		else:
			second_sum += ms
			second_n += 1
		frames += 1
	var mean_ms := physics_sum / maxf(float(frames), 1.0)
	var goblin_us := int(crowd_node.get("profile_usec")) if crowd_node != null else 0
	print("PROBE world n=0 physics_ms=%.2f worst_ms=%.2f half=%.2f/%.2f tick_us=%.0f fps=%d frames=%d ticks=%d goblin_us=%d" % [
		mean_ms, worst, first_sum / maxf(float(first_n), 1.0), second_sum / maxf(float(second_n), 1.0),
		float(finish.total_us) / maxf(float(finish.ticks), 1.0), Engine.get_frames_per_second(),
		frames, finish.ticks, goblin_us])
	quit(0)


func _run_tiers() -> void:
	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	if mesh == null or body_script == null or model_script == null:
		print("PROBE FAIL: a goblin asset did not load")
		quit(1)
		return
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	if native_sleep_arg and boot.get("crowd") != null:
		boot["crowd"].set("native_sleep", true)
	var main: Node = boot["main"]
	var player: Node3D = boot["player"]
	var cm: Node = boot["cm"]
	var crowd_node: Node = boot["crowd"]
	var clock_pair := _tick_clock()
	var finish: TickEnd = clock_pair[1]
	if crowd_node != null:
		# The F3 screen's own counter, switched on so this mode reads exactly what the game reads.
		crowd_node.set("profiling", true)
		if no_push:
			crowd_node.set("push_disabled", true)
	var feet := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if feet == Vector3.INF:
		print("PROBE FAIL: no ground for the crowd's area")
		quit(1)
		return
	var count: int = counts[0] if not counts.is_empty() else 100
	var bodies := _spawn_grid(cm, main, feet, count, mesh, body_script, model_script)
	await _seconds(1.5)
	await _settle_world(cm, 30.0)
	var centre := Vector3.ZERO
	for body in bodies:
		centre += body.global_position
	centre /= maxf(float(bodies.size()), 1.0)
	for at in tier_distances:
		var place := centre + Vector3(at, 0.0, 0.0)
		var ground := _surface(cm, place)
		if ground != Vector3.INF:
			place = ground + Vector3(0.0, 0.5, 0.0)
		if player.has_method("teleport_to"):
			player.call("teleport_to", place)
		await _seconds(1.0)
		# A deterministic crowd: every body back where it was laid out, with nothing to walk and
		# nobody to fight. Goblins stroll -- one of a hundred can walk eighty blocks toward the player
		# -- and a body that happens to be near him is not in either tier, so the layout is restored
		# before anything is timed.
		await _seconds(3.0)
		# The teleport woke the streamer, so the world settles before anything is timed: a chunk
		# install on the main thread is tens of milliseconds of physics and has nothing to do with a
		# crowd. Then the crowd itself has to be parked -- `SLEEP_IDLE_BEFORE_PARK` is 5 s, and a body
		# caught mid-fall after being moved does not park at all until it lands.
		await _settle_world(cm, 60.0)
		# Waited for a SETTLED count rather than for `n-2`: with a budget the policy parks only the
		# bodies ranked outside it, so "all but two" is a number a big crowd never reaches.
		var park_wait := 0.0
		var last_napping := -1
		var steady := 0.0
		while park_wait < 45.0:
			var napping := 0
			for body in bodies:
				# A crowd left to itself strolls, and a stroller has a route, which means it never
				# parks -- and one of a hundred will spend the wait walking towards the player, which
				# is the one thing this reading cannot have. Clearing the errands every frame leaves
				# the crowd where it was laid out: five seconds of standing about and it parks.
				if not bool(body.get("_asleep")):
					body.set("_route", [])
					body.set("_job", 0)
					body.set("_enemy", null)
				if bool(body.get("_asleep")):
					napping += 1
			if napping == last_napping:
				steady += 0.016
				if steady > 2.0:
					break
			else:
				last_napping = napping
				steady = 0.0
			await process_frame
			park_wait += 0.016
		# Sampled over `tier_wait` rather than at one instant: a parked body is awake for its glimpse,
		# and the number that matters is what the crowd costs across a whole period, glimpses included.
		var physics_sum := 0.0
		# The bodies' own counter averaged over the same window as the step. It used to be read once
		# at the end, and one frame's total next to a window's mean is not a comparison: it read 612 us
		# against a 1530 us step and left 918 us of "world" that a no-goblin run then showed was 20 us.
		var goblin_sum := 0.0
		# The crowd's own `poll` bucket, averaged the same way: it is the per-frame floor a body
		# pays whether it thinks or not, and the tier row is where a change to it has to show.
		var poll_sum := 0.0
		var asleep_sum := 0
		# A parked body carries no speed: the crowd does not push it and nothing steps it. Anything
		# above `SLEEP_STILL_SPEED` here is a goblin "running in place" (the pose reads velocity).
		var parked_speed := 0.0
		var frames := 0
		var nearest := 9999.0
		# The bodies' own render-frame clock, read as a pair either side of the window: the F3
		# `Process time` row is this difference over the frames it covers, so the row and the probe
		# cannot disagree about what it means.
		var process_us0 := 0
		var process_frames0 := 0
		# The solve's own rate, read as a pair either side of the window: the crowd's solve is meant
		# to run once per TICK (20 Hz), and every body's accumulator advances on its own `step()`.
		var solves0 := 0
		var solve_us0 := 0
		var sleep_us0 := 0
		var phys0 := Engine.get_physics_frames()
		if crowd_node != null:
			process_us0 = int(crowd_node.get("process_usec"))
			process_frames0 = int(crowd_node.get("process_frames"))
			solves0 = int(crowd_node.get("push_solves"))
			solve_us0 = int(crowd_node.get("solve_usec"))
			sleep_us0 = int(crowd_node.get("sleep_usec"))
		finish.total_us = 0
		finish.ticks = 0
		var t0 := Time.get_ticks_usec()
		while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < tier_wait:
			await process_frame
			frames += 1
			physics_sum += float(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS)) * 1000.0
			if crowd_node != null:
				goblin_sum += float(crowd_node.get("profile_usec"))
				poll_sum += float(crowd_node.get("profile_poll_usec"))
			var napping := 0
			for body in bodies:
				if bool(body.get("_asleep")):
					napping += 1
					var sim = body.get("_sim")
					if sim != null:
						parked_speed = maxf(parked_speed, float(sim.call("get_velocity").length()))
				nearest = minf(nearest, body.global_position.distance_to(player.global_position))
			asleep_sum += napping
			if head_trace and not bodies.is_empty():
				_trace_head(bodies[0])
			if slip_trace:
				_trace_slip(bodies, crowd_node, player, body_script)
			# Held idle for the whole sample too: an awake body that rolls a stroll walks at the
			# player, and a crowd that closes the distance mid-window is measuring a different range.
			for body in bodies:
				if not bool(body.get("_asleep")):
					body.set("_route", [])
					body.set("_job", 0)
					body.set("_enemy", null)
			centre = Vector3.ZERO
			for body in bodies:
				centre += body.global_position
			centre /= maxf(float(bodies.size()), 1.0)
		var process_us := 0
		var process_frames := 0
		if crowd_node != null:
			process_us = int(crowd_node.get("process_usec")) - process_us0
			process_frames = int(crowd_node.get("process_frames")) - process_frames0
		var safe := maxf(float(frames), 1.0)
		var apart := centre.distance_to(player.global_position)
		var line := "PROBE tier n=%d dist=%.1f nearest=%.1f parked=%.0f asleep_avg=%.0f/%d"
		line += " crowd_asleep=%s physics_ms=%.2f fps=%d tier=%s"
		var parked_at := 0
		for body in bodies:
			if bool(body.get("_asleep")):
				parked_at += 1
		line = line % [bodies.size(), apart, nearest, float(parked_at),
			float(asleep_sum) / safe, bodies.size(), _crowd_asleep(), physics_sum / safe,
			int(Engine.get_frames_per_second()),
			"frozen" if apart > 72.0 else "window"]
		line += " parked_speed=%.2f" % parked_speed
		var goblin_us := int(goblin_sum / maxf(float(frames), 1.0))
		var awake := maxi(bodies.size() - parked_at, 0)
		line += " goblin_us=%d per_awake_us=%.1f poll_us=%d tick_us=%.0f process_us=%d" % [goblin_us,
			float(goblin_us) / maxf(float(awake), 1.0),
			int(poll_sum / maxf(float(frames), 1.0)),
			float(finish.total_us) / maxf(float(finish.ticks), 1.0),
			int(float(process_us) / maxf(float(process_frames), 1.0))]
		# How often the whole crowd was actually solved: 20 means the solve is per tick as intended,
		# 40-60 means it is running once a frame and the push is applied three times a tick.
		var elapsed_s := maxf(float(Time.get_ticks_usec() - t0) / 1_000_000.0, 0.001)
		var solves := int(crowd_node.get("push_solves")) - solves0 if crowd_node != null else 0
		line += " push_hz=%.1f phys_hz=%.1f" % [float(solves) / elapsed_s,
			float(Engine.get_physics_frames() - phys0) / elapsed_s]
		# The solve's own cost, per second and per RENDER frame, so the rate change can be read as
		# what it is: the same work done less often.
		var solve_us := float(int(crowd_node.get("solve_usec")) - solve_us0) if crowd_node != null else 0.0
		line += " solve_us_ps=%.0f solve_us_frame=%.1f" % [solve_us / elapsed_s,
			solve_us / maxf(float(frames), 1.0)]
		var sleep_us := float(int(crowd_node.get("sleep_usec")) - sleep_us0) if crowd_node != null else 0.0
		line += " sleep_us_frame=%.1f" % [sleep_us / maxf(float(frames), 1.0)]
		print(line)
	quit(0)


## The ladder's own body: a subclass of `goblin.gd` whose frame is the shipped one cut back to a
## rung. Built here for the reason the switch arms are -- nothing the player runs loads this script,
## so no gameplay file carries a benchmark's flag -- and the top rung calls `_frame_body` rather than
## copying it, so the last row cannot drift from the game without the table saying so.
func _ladder_script(base: Script) -> Script:
	var derived := GDScript.new()
	derived.source_code = ("extends \"%s\"\n\n" % base.resource_path
		+ "## Which rung of the ladder this body runs (see LADDER in the probe).\n"
		+ "var rung := 0\n\n"
		+ "func _process(delta: float) -> void:\n"
		+ "\tif rung < 1 or _sim == null:\n\t\treturn\n"
		+ "\tsuper(delta)\n\n"
		+ "func _physics_process(delta: float) -> void:\n"
		+ "\tif rung < 1 or _sim == null:\n\t\treturn\n"
		# The shipped frame, whole and by name: this is the rung that has to agree with the game.
		+ "\tif rung >= 6:\n\t\t_frame_body(delta)\n\t\treturn\n"
		+ "\tif rung >= 4 and _crowd != null and is_instance_valid(_crowd) and _crowd.has_method(\"poll_tick\"):\n"
		+ "\t\t_crowd.call(\"poll_tick\")\n"
		+ "\tvar now := int(_sim.get_tick_count())\n"
		+ "\tvar ticks := now - _last_ticks\n"
		+ "\t_last_ticks = now\n"
		+ "\tif rung >= 2 and ticks > 0:\n\t\t_advance_ticks(ticks)\n"
		+ "\tif rung >= 3 and ticks > 0:\n\t\t_steer()\n"
		+ "\t_sim.step(delta, _wish, _jump, false, false, _yaw, get_speed_multiplier())\n"
		+ "\t_jump = false\n"
		+ "\t_drawn_prev = _drawn_cur\n"
		+ "\t_drawn_cur = _sim.get_position()\n"
		+ "\tglobal_position = _drawn_cur\n"
		+ "\tif rung >= 2:\n"
		+ "\t\tvar hurt: float = float(_sim.consume_damage())\n"
		+ "\t\tif hurt > 0.0:\n\t\t\t_take_hurt(hurt)\n")
	if derived.reload() != OK:
		print("PROBE FAIL: could not derive the ladder goblin from %s" % base.resource_path)
		ok = false
		return null
	return derived


## Move every body to a rung. The crowd membership follows the rung: `_advance_ticks` calls
## `push_tick` itself when a body has a crowd, so a body registered at `tick` would price the mutual
## push there and the `crowd` rung would then add only the poll.
func _set_rung(bodies: Array, crowd: Node, rung: int) -> void:
	for body in bodies:
		if not is_instance_valid(body):
			continue
		var sim = body.get("_sim")
		var joined: bool = body.get("_crowd") != null
		if rung >= 4:
			if not joined and crowd != null and sim != null:
				body.set("_crowd", crowd)
				crowd.call("register", sim)
		elif joined:
			# Un-park BEFORE leaving: `note_asleep` is what empties the crowd's `_parked` set, and a
			# sim left in it is an obstacle no push may move when it is registered again.
			body.call("_set_asleep", false)
			if crowd != null and sim != null:
				crowd.call("unregister", sim)
			body.set("_crowd", null)
		body.set("rung", rung)


## A body back where the grid laid it out, with nothing in hand: the same starting state for every
## rung, so a difference between two rows is the subsystem and not a walk that happened in between.
func _place_body(body: Node3D, at: Vector3, rung: int) -> void:
	body.call("_set_asleep", false)
	body.set("_route", [])
	body.set("_job", 0)
	body.set("_enemy", null)
	body.set("_idle_ticks", 0 if rung >= 5 else SILENCED_IDLE)
	body.set("_sleep_seconds", 0.0)
	body.set("_sleep_check", 0.0)
	body.set("_sleep_window", 0.0)
	body.set("_sleep_slept", false)
	body.set("_wish", Vector3.ZERO)
	body.set("_jump", false)
	var sim = body.get("_sim")
	if sim != null:
		sim.call("reset", at)
		body.set("_last_ticks", int(sim.call("get_tick_count")))
	body.set("_drawn_prev", at)
	body.set("_drawn_cur", at)
	body.global_position = at


## One rung's window. The two monitors the rest of the probe reads, which are the main thread's own
## cost: for a rung that runs no body frame, what is left is the draws, the textures and the model's
## own `_process` pose.
func _ladder_sample(bodies: Array, player: Node3D) -> Dictionary:
	await _seconds(SETTLE_SECONDS)
	var process_sum := 0.0
	var physics_sum := 0.0
	var worst := 0.0
	var frames := 0
	var draws := 0
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < window:
		await process_frame
		frames += 1
		var p := float(Performance.get_monitor(Performance.TIME_PROCESS)) * 1000.0
		var q := float(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS)) * 1000.0
		process_sum += p
		physics_sum += q
		worst = maxf(worst, p + q)
		draws = maxi(draws, int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)))
	var parked := 0
	var moving := 0
	var held := 0
	var far := 0.0
	# Bodies whose own state has gone non-finite, by field: a rung that does this is not a
	# measurement, and the batch reports it as a NaN part quaternion several frames later.
	var bad := {"pos": 0, "vel": 0, "swing": 0, "look": 0, "yaw": 0, "step": 0}
	for body in bodies:
		if not is_instance_valid(body):
			continue
		if bool(body.get("_asleep")):
			parked += 1
		if int(body.get("main_hand_item")) > 0:
			held += 1
		var sim = body.get("_sim")
		if sim != null:
			if not (sim.call("get_tick_position") as Vector3).is_finite():
				bad["pos"] += 1
			var speed: Vector3 = sim.call("get_velocity")
			if not speed.is_finite():
				bad["vel"] += 1
			if speed.length() > 0.1:
				moving += 1
		var point = body.get("_look_point")
		if point is Vector3 and not (point as Vector3).is_finite():
			bad["look"] += 1
		if not is_finite(float(body.get("_yaw"))) or not is_finite(float(body.get("_yaw_target"))):
			bad["yaw"] += 1
		var model: Node = body.get_node_or_null(NodePath("Model"))
		if model != null:
			if not is_finite(float(model.get("_swing"))):
				bad["swing"] += 1
			var step_q = model.get("_step_q")
			if step_q is Quaternion and not (step_q as Quaternion).is_finite():
				bad["step"] += 1
		far = maxf(far, body.global_position.distance_to(player.global_position))
	return {
		"physics": physics_sum / maxf(float(frames), 1.0),
		"process": process_sum / maxf(float(frames), 1.0),
		"worst": worst,
		"fps": Engine.get_frames_per_second(),
		"draws": draws,
		"parked": parked,
		"moving": moving,
		"held": held,
		"far": far,
		"bad": bad,
	}


## One table row. `step` is the rise from the row above it AT THE SAME SPOT -- that subsystem's own
## cost -- and is left at zero for `empty` and for the first rung.
func _ladder_row(spot: String, name: String, row: Dictionary, step: float) -> void:
	var shown := "--"
	if step > 0.0:
		shown = "+%.2f" % step
	elif step < 0.0:
		shown = "%.2f" % step
	print("PROBE ladder at=%-5s %-6s physics_ms=%.2f step=%s process_ms=%.2f worst_ms=%.2f"
		% [spot, name, float(row["physics"]), shown, float(row["process"]), float(row["worst"])]
		+ " fps=%d draws=%d moving=%d parked=%d held=%d far=%.1f" % [int(row["fps"]),
			int(row["draws"]), int(row["moving"]), int(row["parked"]), int(row["held"]),
			float(row["far"])]
		+ " nan(pos/vel/swing/look/yaw/step)=%d/%d/%d/%d/%d/%d" % [int(row["bad"]["pos"]),
			int(row["bad"]["vel"]), int(row["bad"]["swing"]), int(row["bad"]["look"]),
			int(row["bad"]["yaw"]), int(row["bad"]["step"])])


## `-- --session`: the crowd priced inside a real frame.
##
## The ladder and the arms both measure a crowd on a world that has already settled, which is the
## wrong denominator: nobody plays standing still, and the answer a player cares about is what
## share of a MOVING session the goblins are. So this boots `Main.tscn`, spawns `--n=` goblins in
## view, and walks the player a square (a few blocks every few seconds) while it reads the probe's
## own monitors -- `TIME_PROCESS`, `TIME_PHYSICS_PROCESS`, fps, worst frame, draw calls -- plus the
## crowd's `profile_usec`, which is its bodies' whole `_physics_process` summed per physics frame.
##
## The world's own split is not inferred: the engine's per-frame phase table prints at exit
## (`perf_report`), so chunk loading, the dirty mesh queue, the fluid advance and the light stages
## are read from the same run the crowd's number came from, at the same moment. `--n=0` is the
## same walk with nobody in it, for the denominator.
func _run_session() -> void:
	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = null if bare_hosts else load(MODEL_SCRIPT)
	if mesh == null or body_script == null or (model_script == null and not bare_hosts):
		print("PROBE FAIL: a goblin asset did not load")
		quit(1)
		return
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	var main: Node = boot["main"]
	var player: Node3D = boot["player"]
	var cm: Node = boot["cm"]
	var crowd_node: Node = boot["crowd"]
	for body in _goblins(main):
		if is_instance_valid(body):
			body.queue_free()
	if crowd_node != null:
		crowd_node.set("profiling", true)
	await _seconds(1.0)
	await _settle_world(cm, 90.0)
	var anchor := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if anchor == Vector3.INF:
		print("PROBE FAIL: no ground for the crowd")
		quit(1)
		return
	var bodies := _spawn_grid(cm, main, anchor, counts[0], mesh, body_script, model_script)
	await _seconds(2.0)
	await _settle_world(cm, 90.0)
	# The batch's OWN clock: pose and draw together, one pass over the crowd, the same counter the
	# F3 screen reads. It is the only way to separate the body pass from the rest of a frame --
	# subtracting a no-crowd run cannot, because the two runs are not the same frame.
	var batch: Node = root.get_node_or_null("BodyBatch")
	var clock0: Dictionary = {}
	if batch != null and batch.has_method("get_crowd_clock"):
		clock0 = batch.call("get_crowd_clock")
	# WALL CLOCK, per rendered frame: the gap between one `process_frame` and the next. This is the
	# only frame-time number here that is not an engine monitor, and the docs' own measurements say
	# `TIME_PROCESS` and `TIME_PHYSICS_PROCESS` over-report (1.68 ms from the monitor against 689 us
	# from a clock around the same tick), so a delta between two runs is taken from this one.
	var wall_sum := 0.0
	var wall_worst := 0.0
	var prev_us := Time.get_ticks_usec()
	var process_sum := 0.0
	var physics_sum := 0.0
	var crowd_sum := 0.0
	var phys_frames := 0
	var frames := 0
	var worst := 0.0
	var draws := 0
	var last_phys := -1
	var next_move := 0.0
	var corner := 0
	var square := [Vector3(walk_step, 0.0, 0.0), Vector3(0.0, 0.0, walk_step),
		Vector3(-walk_step, 0.0, 0.0), Vector3(0.0, 0.0, -walk_step)]
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < window:
		await process_frame
		frames += 1
		var p := float(Performance.get_monitor(Performance.TIME_PROCESS)) * 1000.0
		var q := float(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS)) * 1000.0
		process_sum += p
		physics_sum += q
		worst = maxf(worst, p + q)
		draws = maxi(draws, int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)))
		var now_us := Time.get_ticks_usec()
		var wall := float(now_us - prev_us) / 1000.0
		prev_us = now_us
		wall_sum += wall
		wall_worst = maxf(wall_worst, wall)
		# `profile_usec` is a PHYSICS frame's total, so it is summed once per physics frame and not
		# once per rendered one -- a render frame that ran no physics step would otherwise count the
		# previous step's crowd again.
		var phys := Engine.get_physics_frames()
		if phys != last_phys:
			last_phys = phys
			phys_frames += 1
			if crowd_node != null:
				crowd_sum += float(crowd_node.get("profile_usec"))
		var elapsed := float(Time.get_ticks_usec() - t0) / 1_000_000.0
		if elapsed >= next_move:
			next_move += 4.0
			# The crowd walks WITH the player: the question is what goblins cost in a frame that is
			# also streaming, so they cannot be left behind by the first step and quietly stop costing
			# anything. `reset` is the sim's own "put the body here, at rest".
			var step: Vector3 = square[corner % square.size()]
			corner += 1
			if player.has_method("teleport_to"):
				player.call("teleport_to", player.global_position + step)
			for body in bodies:
				if not is_instance_valid(body):
					continue
				var moved: Vector3 = body.global_position + step
				var sim = body.get("_sim")
				if sim != null:
					sim.call("reset", moved)
				body.global_position = moved
	var body_us := 0.0
	if batch != null and batch.has_method("get_crowd_clock"):
		var clock1: Dictionary = batch.call("get_crowd_clock")
		var drawn := int(clock1.get("count", 0)) - int(clock0.get("count", 0))
		if drawn > 0:
			body_us = float(int(clock1.get("total_us", 0)) - int(clock0.get("total_us", 0))) \
				/ float(drawn)
	var crowd_us := crowd_sum / maxf(float(phys_frames), 1.0)
	var mean_physics_us := physics_sum / maxf(float(frames), 1.0) * 1000.0
	print("PROBE session n=%d window=%.0fs process_ms=%.2f physics_ms=%.2f goblin_us=%.0f "
		% [bodies.size(), window, process_sum / maxf(float(frames), 1.0),
			physics_sum / maxf(float(frames), 1.0), crowd_us]
		+ "share_of_physics=%.0f%% body_us=%.0f fps=%d worst_ms=%.2f draws=%d frames=%d phys_frames=%d"
		% [100.0 * crowd_us / maxf(mean_physics_us, 1.0), body_us,
			Engine.get_frames_per_second(), worst, draws, frames, phys_frames]
		+ " wall_ms=%.2f wall_worst_ms=%.2f"
		% [wall_sum / maxf(float(frames), 1.0), wall_worst])
	for body in bodies:
		if is_instance_valid(body):
			body.queue_free()
	await _seconds(0.5)
	quit(0 if ok else 1)


## `-- --ladder`: the cost table. One crowd, reset between rungs, read at each of `ladder_spots`;
## see `LADDER` for what each rung switches on and why the crowd joins at rung four.
func _run_ladder() -> void:
	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	if mesh == null or body_script == null or model_script == null:
		print("PROBE FAIL: a goblin asset did not load")
		quit(1)
		return
	var ladder_script := _ladder_script(body_script)
	if ladder_script == null:
		quit(1)
		return
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	var main: Node = boot["main"]
	var player: Node3D = boot["player"]
	var cm: Node = boot["cm"]
	# A saved world may already hold a crowd; the table is the hundred this mode spawns.
	for body in _goblins(main):
		if is_instance_valid(body):
			body.queue_free()
	await _seconds(0.5)
	# The session's trace, claimed and muted: a hundred bodies writing a line a second each would be
	# the recorder's cost rather than the crowd's.
	var nav: GDScript = load(NAV_TRACE)
	if nav != null:
		nav.set("muted", true)
		nav.call("claim")
	var count: int = counts[0] if not counts.is_empty() else 100
	var anchor := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if anchor == Vector3.INF:
		print("PROBE FAIL: no ground for the crowd's area")
		quit(1)
		return
	print("PROBE ladder n=%d window=%.1fs rungs=%d spots=%s" % [count, window, LADDER.size(),
		str(ladder_spots)])
	# The same world at the same spot with nobody in it: every row below is read against this.
	var none: Array[Node3D] = []
	var empty := await _ladder_sample(none, player)
	_ladder_row("-", "empty", empty, 0.0)
	var bodies := _spawn_grid(cm, main, anchor, count, mesh, ladder_script, model_script)
	var spawn_points: Array[Vector3] = []
	var centre := Vector3.ZERO
	for body in bodies:
		spawn_points.append(body.global_position)
		centre += body.global_position
	centre /= maxf(float(bodies.size()), 1.0)
	await _seconds(1.0)
	await _settle_world(cm, 60.0)
	for at in ladder_spots:
		# The player moves and the crowd does not -- `--tiers`' own arrangement -- so the range a rung
		# is read at is exactly `at`, and the same hundred boxes are read at every spot.
		var place := _surface(cm, centre + Vector3(at, 0.0, 0.0))
		if place != Vector3.INF and player.has_method("teleport_to"):
			player.call("teleport_to", place + Vector3(0.0, 0.5, 0.0))
		await _seconds(1.0)
		await _settle_world(cm, 60.0)
		var previous := -1.0
		for i in LADDER.size():
			_set_rung(bodies, boot["crowd"], i)
			for j in bodies.size():
				if is_instance_valid(bodies[j]):
					_place_body(bodies[j], spawn_points[j], i)
			await _settle_world(cm, 30.0)
			var row := await _ladder_sample(bodies, player)
			var step := 0.0
			if previous >= 0.0:
				step = float(row["physics"]) - previous
			previous = float(row["physics"])
			_ladder_row("%.0f" % at, LADDER[i][0], row, step)
			if i == LADDER.size() - 1 and at > 40.0 and int(row["parked"]) == 0:
				print("PROBE NOTE: the sleep rung parked nothing at %.0f blocks" % at)
	for body in bodies:
		if is_instance_valid(body):
			body.queue_free()
	await _seconds(0.5)
	quit(0 if ok else 1)


func _run() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE FAIL: Main.tscn missing")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	var cm := main.get_node_or_null("ChunkManager")
	if player == null or cm == null:
		print("PROBE FAIL: Main.tscn has no Player / ChunkManager")
		quit(1)
		return
	for child in main.get_children():
		if child is CanvasLayer:
			child.visible = false
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	# The baseline is a SETTLED world: a chunk install on the main thread is tens of milliseconds
	# of physics time and has nothing to do with the crowd.
	await _settle_world(cm, 90.0)
	await _seconds(1.0)

	# The session's trace, claimed and muted: a hundred bodies writing a line a second each would
	# be the recorder's cost, not the crowd's.
	var nav: GDScript = load(NAV_TRACE)
	if nav != null:
		nav.set("muted", true)
		nav.call("claim")

	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	if mesh == null or body_script == null or model_script == null:
		print("PROBE FAIL: a goblin asset or script did not load")
		quit(1)
		return

	var feet := _surface(cm, player.global_position + Vector3(0.0, 0.0, -crowd_distance))
	if feet == Vector3.INF:
		print("PROBE FAIL: no ground for the crowd's area")
		quit(1)
		return
	# The crowd's own LEVEL, which every stand has to be within STAND_SLACK of; the grid is laid
	# out from `origin` and each body then takes its own column's top (see _spawn_grid).
	var origin := feet

	for count in counts:
		for body in _goblins(main):
			if is_instance_valid(body):
				body.queue_free()
		await _seconds(0.5)
		var bodies := _spawn_grid(cm, main, origin, count, mesh, body_script, model_script)
		# Let them land, and let the chunks the grid woke finish installing: a body still falling
		# is the sim's, not the scenario's, and an install is the world's.
		await _seconds(1.5)
		await _settle_world(cm, 30.0)
		if not arms_only:
			for scenario in SCENARIOS:
				_prepare(bodies, player, scenario)
				await _measure(cm, bodies, player, scenario,
					scenario == "moving chase" or scenario == "paths")
		# The decision layer priced on one crowd in one state: the override is a script, so it cannot
		# be the bodies above, but the two windows below run on the SAME bodies, standing, in the
		# `sim` state -- so the sim, the collision and the crowd's push are the same in both and only
		# `_steer` differs. Alternated, because two windows of one build disagree by tens of percent.
		if count > 0 or arms_only:
			var switched := _switchable_script(body_script)
			if switched != null:
				for body in bodies:
					if is_instance_valid(body):
						body.queue_free()
				await _seconds(0.5)
				var still := _spawn_grid(cm, main, origin, count, mesh, switched, model_script)
				var gate := {}
				var poll := {}
				for body in still:
					if is_instance_valid(body):
						body.set("probe_player", player)
						body.set("probe_gate", gate)
						body.set("probe_poll", poll)
						body.set("no_game_sleep", not game_sleep)
				await _seconds(1.5)
				await _settle_world(cm, 30.0)
				_prepare(still, player, "sim")
				if tick_prof_arg:
					for body in still:
						if is_instance_valid(body):
							body.set("tick_prof", true)
				var arms: Array = SWITCHES
				if poll_only:
					arms = POLL_ARMS
				elif arms_only and not switch_only:
					arms = LAYER_ARMS
				for _round in SWITCH_ROUNDS:
					for arm in arms:
						# Every flag cleared first, so an arm carries exactly one removal.
						for body in still:
							if is_instance_valid(body):
								body.set("skip_steer", false)
								body.set("skip_ticks", false)
								body.set("skip_position", false)
								body.set("pump_on_tick", false)
								body.set("skip_step", false)
								body.set("idle_10hz", false)
								body.set("sleep_when_idle", false)
								body.set("sleep_radius", 6.0)
								body.set("sleep_policy", 0)
								body.set("sleep_total", 0.0)
								body.set("sleep_window", 0.0)
								body.set("skip_gaze", false)
								body.set("skip_loot", false)
								body.set("skip_plan", false)
								body.set("use_poll", false)
								body.set("sleep_parks", 0)
								body.set("sleep_pumps", 0)
								body.set("pump_adv_us", 0)
								body.set("pump_steer_us", 0)
								body.set("pump_step_us", 0)
								# The two clocks below are the arms' own accumulators: an arm that starts with the
								# previous arm's would pump or tick on its first frame.
								body.set("fed_total", 0.0)
								body.set("pumps", 0)
								body.set("layer_ticks", 0)
						var flags: Dictionary = arm[1]
						for flag_name in flags:
							for body in still:
								if is_instance_valid(body):
									body.set(flag_name, flags[flag_name])
						await _measure(cm, still, player, arm[0], false)
						if tick_prof_arg:
							_print_tick_profile(still)
						if poll_only and arm[0] == SHARED_POLL and not still.is_empty():
							# Proof the pass is live DURING the window it is priced over: a poll left behind would
							# read as `gaze off` and flatter the arm. The tick has to be the body's own.
							print("PROBE poll live arm=%s poll_tick=%s body_tick=%s player=%s"
								% [arm[0], str(poll.get("tick")), str(still[0].get("_last_ticks")),
									str(poll.get("player") != null)])
				var runs_sleep := false
				for arm in arms:
					if (arm[1] as Dictionary).has("sleep_when_idle"):
						runs_sleep = true
				if game_sleep:
					# The game's own policy parks this crowd, so its wake path is worth the same check.
					runs_sleep = true
				if runs_sleep and not still.is_empty():
					await _wake_check(still, player, origin)
				if player.has_method("teleport_to"):
					player.call("teleport_to", origin + Vector3(0.0, 0.0, -crowd_distance))
				bodies = still
		for body in bodies:
			if is_instance_valid(body):
				body.queue_free()
	await _seconds(0.5)

	print("PROBE swarm done: %d count(s) x %d scenario(s) + %d switch arm(s); the table is above. "
		% [counts.size(), 0 if arms_only else SCENARIOS.size(),
			LAYER_ARMS.size() if arms_only else SWITCHES.size()]
		+ "moves with n is not the crowd's six (probes/probe_goblin_drawcalls.gd pins that flat).")
	quit(0 if ok else 1)
