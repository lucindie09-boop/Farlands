extends SceneTree
## Headless measurement of a MIXED crowd: bodies of several behaviour profiles in one world, at
## the same positions, for the same number of frames, in the same scene.
##
## The matrix is the arguments, so one run is one arm and the shell drives the rest:
##
##   probes/probe_mob_behavior_swarm.gd -- --bodies=280 --types=goblin_pack,wolf_pack
##   probes/probe_mob_behavior_swarm.gd -- --bodies=500 --types=goblin_pack,zombie_pursuer,wolf_pack,deer_herd
##
## Each arm reports BOTH halves: an idle crowd standing on its own pad, then the same crowd in a
## fight (every body given the player as a target, every sixth one hurt enough to run). Frame time
## is the WALL clock between two `process_frame`s -- the engine's `TIME_PROCESS` and
## `TIME_PHYSICS_PROCESS` monitors over-report by a wide margin in a headless run (the crowd
## probe's own notes measure 1.68 ms on the monitor against 689 us) -- and the percentiles are
## over those samples, because an average alone hides the spike a mixed crowd is judged by. The
## first ten frames are discarded: a streaming world's first frames are the streamer's, not the
## crowd's.
##
##   Godot --headless --path <project> --script res://probes/probe_mob_behavior_swarm.gd -- ...
##
## Nothing here writes to the user's world: it pads its own floor, as `probe_mob_push.gd` does.

const W := preload("res://probes/probe_world.gd")
## A crowd that never strolls: the idle arm is a STANDING crowd, and a stroll would measure the
## planner rather than the crowd.
const SILENCED_IDLE := 1000000
var frames_wanted := 240
const SETTLE := 90
## Bodies per row, so a 280-body crowd is 17 x 17 rather than one long line the push has to
## untangle from the ends.
const SPACING := 1.15

var ok := true
var bodies: Array[Goblin] = []
var arm_types: Array[String] = []


func _initialize() -> void:
	_run()


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _option(name: String, fallback: String) -> String:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--" + name + "="):
			return arg.split("=", true, 1)[1]
	return fallback


func _percentile(sorted_ms: Array[float], fraction: float) -> float:
	if sorted_ms.is_empty():
		return 0.0
	var at := clampi(int(ceil(fraction * float(sorted_ms.size()))) - 1, 0,
		sorted_ms.size() - 1)
	return sorted_ms[at]


## One frame's cost of one `decide` call, over a thousand of them: the AI decision itself, with
## no world and no body in it.
func _decision_us(profile: String) -> float:
	var state := {
		"health": 12.0, "max_health": 12.0, "follow_range": 35.0, "has_target": true,
		"target_dead": false, "sees": true, "wet": false, "has_route": false, "gap": 3.0,
		"away": 3.0, "dy": 0.0, "anger_ticks": 400,
	}
	var start := Time.get_ticks_usec()
	for i in 1000:
		MobBehaviors.decide(profile, state)
	return float(Time.get_ticks_usec() - start) / 1000.0


func _run() -> void:
	if not MobBehaviors.load("res://data/mobs.json", "res://data/behaviors.json"):
		print("PROBE FAIL: the shipped pair did not load (%s)" % MobBehaviors.last_error())
		quit(1)
		return
	# The same crowd every time: anger windows and re-plan clocks are rolled from the global RNG,
	# and an unseeded run makes two arms of the same size incomparable -- the four-profile fight
	# arm moved 0.79-1.70 ms between runs only because its bodies rolled different chases.
	seed(1)
	frames_wanted = maxi(int(_option("frames", "240")), 20)
	var wanted := maxi(int(_option("bodies", "280")), 1)
	var types: Array[String] = []
	for name in _option("types", "goblin_pack").split(",", false):
		if MobBehaviors.profile(name).is_empty():
			print("PROBE FAIL: no profile named %s" % name)
			quit(1)
			return
		types.append(name)
	arm_types = types

	root.add_child((load("res://Main.tscn") as PackedScene).instantiate())
	var main: Node = root.get_child(root.get_child_count() - 1)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	var cm := main.get_node_or_null("ChunkManager")
	var crowd := main.get_node_or_null("MobCrowd")
	if player == null or cm == null:
		print("PROBE FAIL: the world has no Player or ChunkManager")
		quit(1)
		return
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	if not await W.wait_settled(self, cm):
		print("PROBE FAIL: the world never settled")
		quit(1)
		return

	# The ground the crowd stands on, found the way every body probe finds it: the surface of a
	# column, asked of a spare body's own resolver, and a pad of our own if the world has no level
	# square that big.
	var ruler := Goblin.new()
	ruler.position = player.global_position
	main.add_child(ruler)
	ruler.remove_from_group("goblin")
	var rsim: Object = ruler.get("_sim")
	var side := int(ceil(sqrt(float(wanted))))
	var reach_cells := int(ceil(float(side) * SPACING * 0.5)) + 1
	var centre := Vector3.INF
	if rsim != null:
		centre = W.flat_spot(rsim, floori(player.global_position.x),
			floori(player.global_position.z), floori(player.global_position.y) + 40, reach_cells)
	var padded := false
	if centre == Vector3.INF:
		var px := floori(player.global_position.x)
		var pz := floori(player.global_position.z)
		var py := floori(player.global_position.y) + 1
		if rsim != null:
			var top := W.stand_in_column(rsim, px, pz, floori(player.global_position.y) + 40)
			if top >= 0:
				py = top
		padded = await W.pad(self, cm, rsim, px, py - 1, pz, reach_cells + 1, reach_cells + 1,
			maxi(side, 6))
		if not padded:
			print("PROBE FAIL: the world has no ground for a %d-body crowd, and the pad failed"
				% wanted)
			quit(1)
			return
		centre = Vector3(float(px) + 0.5, float(py), float(pz) + 0.5)
	print("PROBE crowd wanted=%d types=%s ground=%s padded=%s" % [wanted, str(types),
		str(centre), str(padded)])
	ruler.queue_free()
	for i in 3:
		await process_frame

	# --- The crowd, in a grid so every body is one body's width from its neighbours
	var half := float(side - 1) * 0.5
	for i in wanted:
		var col := i % side
		var row := i / side
		var at := centre + Vector3((float(col) - half) * SPACING, 0.0,
			(float(row) - half) * SPACING)
		var body := Goblin.new()
		body.name = "Crowd%d" % i
		body.position = at
		main.add_child(body)
		body.set("_idle_ticks", SILENCED_IDLE)
		body.set("_max_health", 100000.0)
		body.set("_health", 100000.0)
		# The profile is the whole difference between the bodies in a mixed arm: one native class,
		# one resolved profile each, no per-mob subclass and no per-frame dispatch.
		body.set("_behavior", types[i % types.size()])
		bodies.append(body)
	for i in SETTLE:
		await process_frame
	var counts := {}
	for body in bodies:
		var name := String(body.get("_behavior"))
		counts[name] = int(counts.get(name, 0)) + 1
	print("PROBE spawned %d %s" % [bodies.size(), str(counts)])

	await _measure("idle", cm, crowd, types[0])
	# --- The same crowd in a fight: every body has a target, and every sixth is hurt enough to run
	#
	# Hurt, not nearly dead: the flee threshold is a HEALTH FRACTION, so 2000 of 100000 runs while
	# 2 of 100000 would be one punch from `die()`, and a dead body is a freed instance the next
	# read would trip over. The crowd keeps its size for the whole arm.
	for i in bodies.size():
		var body := bodies[i]
		if i % 6 == 0:
			body.set("_health", 2000.0)
		body.set("_enemy", player)
	for i in 30:
		await process_frame
	await _measure("combat", cm, crowd, types[0])

	for body in bodies:
		if is_instance_valid(body):
			body.queue_free()
	bodies.clear()
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)


func _measure(label: String, cm: Node, crowd: Node, profile: String) -> void:
	# Two passes, because reading a body's own timers costs more than the timers say: the first
	# pass touches nothing per body and is the frame time, the second reads every body's share and
	# reports the crowd's own microseconds, which is the number a crowd is judged on.
	var frame_ms: Array[float] = []
	var last := Time.get_ticks_usec()
	for i in frames_wanted:
		await process_frame
		var now := Time.get_ticks_usec()
		if i >= 10:
			frame_ms.append(float(now - last) / 1000.0)
		last = now

	if crowd != null:
		crowd.set("profiling", true)
	var body_us: Array[float] = []
	var paths_before := int((cm.call("get_path_stats") as Dictionary).get("finished", 0))
	var profile_before := int(crowd.get("profile_tick_usec")) if crowd != null else 0
	var sleep_before := int(crowd.get("sleep_usec")) if crowd != null else 0
	var mem_before := float(Performance.get_monitor(Performance.MEMORY_STATIC))
	print("PROBE pass %s: frame time done (%d frames)" % [label, frame_ms.size()])
	var physics_frames := 0
	while physics_frames < frames_wanted:
		await physics_frame
		var us := 0
		for body in bodies:
			if not is_instance_valid(body):
				continue
			# A parked body does not run its own frame at all, so its counters are the ones it had
			# when the sleep policy turned it off. Summing those is counting an old frame again --
			# which is how a 400-body arm once "spent" 59 ms in a 9.5 ms frame.
			if bool(body.get("_asleep")):
				continue
			us += int(body.get("_tick_us")) + int(body.get("_steer_us")) + int(body.get("_step_us"))
		if physics_frames >= 10:
			body_us.append(float(us))
		physics_frames += 1
	print("PROBE pass %s: body time done (%d physics frames)" % [label, body_us.size()])
	var paths_after := int((cm.call("get_path_stats") as Dictionary).get("finished", 0))
	var profile_after := int(crowd.get("profile_tick_usec")) if crowd != null else 0
	var sleep_after := int(crowd.get("sleep_usec")) if crowd != null else 0
	var mem_kib := (float(Performance.get_monitor(Performance.MEMORY_STATIC)) - mem_before) / 1024.0
	if crowd != null:
		crowd.set("profiling", false)

	var asleep := 0
	var alive := 0
	for body in bodies:
		if not is_instance_valid(body):
			continue
		alive += 1
		if bool(body.get("_asleep")):
			asleep += 1
	if alive != bodies.size():
		print("PROBE note: %s lost %d of %d bodies" % [label, bodies.size() - alive, bodies.size()])
	var sorted_ms := frame_ms.duplicate()
	sorted_ms.sort()
	var total := 0.0
	for ms in frame_ms:
		total += ms
	var avg := total / float(maxi(frame_ms.size(), 1))
	var p95 := _percentile(sorted_ms, 0.95)
	var p99 := _percentile(sorted_ms, 0.99)
	var worst := 0.0 if sorted_ms.is_empty() else float(sorted_ms[sorted_ms.size() - 1])
	var sorted_us := body_us.duplicate()
	sorted_us.sort()
	var us_total := 0.0
	for us in body_us:
		us_total += us
	var us_avg := us_total / float(maxi(body_us.size(), 1))
	print("PROBE arm n=%d alive=%d types=%s scenario=%s frames=%d avg_ms=%.3f p95_ms=%.3f p99_ms=%.3f max_ms=%.3f body_us=%.1f body_p95_us=%.1f body_p99_us=%.1f ai_us=%.3f paths_s=%.1f sleep_us=%.2f mem_kib=%.1f asleep=%d"
		% [bodies.size(), alive, str(arm_types), label, frame_ms.size(), avg, p95, p99, worst, us_avg,
			_percentile(sorted_us, 0.95), _percentile(sorted_us, 0.99),
			_decision_us(profile), float(paths_after - paths_before), 
			float(sleep_after - sleep_before) / float(maxi(frames_wanted, 1)), mem_kib, asleep])
	if p99 > 0.0 and avg > 0.0 and p99 / avg > 8.0:
		# A P99 more than eight times the average is the spike a mixed crowd is judged by; it is
		# reported rather than failed, because a headless run's first frames are a streamer's.
		print("PROBE note: %s P99 is %.1fx the average" % [label, p99 / avg])
