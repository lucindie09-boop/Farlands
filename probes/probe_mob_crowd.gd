extends SceneTree
## The native MobCrowd's own behaviour, without a crowd of goblins around it.
##
## The swarm probe prices the node in the world; this one pins the wiring that a future change
## could break silently: registration order, the exact `Bodies.push_pairs` answer, the parked-body
## skip, a removed body, the empty-set clamp, the eight wake slots a frame, the shared poll and
## the player append/push.
##
##   "$GODOT" --headless --path . --script res://probes/probe_mob_crowd.gd

const BODY := Vector3(0.6, 1.8, 0.6)
const COUNT := 10

var ok := true


func _initialize() -> void:
	_run()


func _fail(message: String) -> void:
	ok = false
	printerr("FAIL " + message)


func _run() -> void:
	var crowd := MobCrowd.new()
	root.add_child(crowd)
	await process_frame

	var sims: Array[MobBody] = []
	var bases: Array[Vector3] = []
	for i in COUNT:
		var sim := MobBody.new()
		var at := Vector3(float(i % 5) * 0.4, 0.0, float(i / 5) * 0.4)
		sim.reset(at)
		bases.append(at)
		sims.append(sim)
		crowd.call("register", sim)
		crowd.call("register", sim)  # idempotent

	# The exact push the batch answers, computed by the same binding the solve calls.
	var positions := PackedVector3Array()
	var sizes := PackedVector3Array()
	for i in COUNT:
		positions.push_back(bases[i])
		sizes.push_back(BODY)
	var expected := Bodies.push_pairs(positions, sizes)
	if expected.size() != COUNT:
		_fail("push_pairs answered %d deltas" % expected.size())
		quit(1)
		return

	crowd.call("_solve")
	for i in COUNT:
		if sims[i].get_velocity().distance_to(expected[i]) > 0.00001:
			_fail("body %d moved %s, expected %s" % [i, sims[i].get_velocity(), expected[i]])
	print("PROBE mob_crowd solve bodies=%d mismatches=%d" % [COUNT, 0 if ok else 1])

	# A parked body is an obstacle, not a mover: its delta is skipped while the rest still move.
	for i in COUNT:
		sims[i].reset(bases[i])
	crowd.call("note_asleep", true, sims[0])
	crowd.call("_solve")
	if sims[0].get_velocity() != Vector3.ZERO:
		_fail("parked body was pushed")
	if sims[1].get_velocity().distance_to(expected[1]) > 0.00001:
		_fail("awake body was not pushed")
	crowd.call("note_asleep", false, sims[0])
	if int(crowd.get("asleep_count")) != 0:
		_fail("asleep_count did not return to zero")
	crowd.call("note_asleep", false, sims[0])
	if int(crowd.get("asleep_count")) != 0:
		_fail("asleep_count went below zero")
	crowd.call("note_asleep", true)
	if int(crowd.get("asleep_count")) != 1:
		_fail("note_asleep's no-sim form did not count")
	crowd.call("note_asleep", false)
	if int(crowd.get("asleep_count")) != 0:
		_fail("note_asleep's no-sim form did not clear")

	# Removing a body takes it out of the solve, not just out of the array.
	for i in COUNT:
		sims[i].reset(bases[i])
	crowd.call("unregister", sims[1])
	crowd.call("_solve")
	if sims[1].get_velocity() != Vector3.ZERO:
		_fail("unregistered body was pushed")

	# A parked body unregistered and re-registered without a wake report is still parked, as in
	# the script: `unregister` must not quietly clear the parked set, and `_parked` is readable.
	var parked := MobBody.new()
	parked.reset(Vector3(5.0, 0.0, 5.0))
	crowd.call("register", parked)
	crowd.call("note_asleep", true, parked)
	if not (crowd.get("_parked") as Dictionary).has(parked):
		_fail("_parked did not record a parked body")
	crowd.call("unregister", parked)
	crowd.call("register", parked)
	crowd.call("_solve")
	if parked.get_velocity() != Vector3.ZERO:
		_fail("re-registered parked body was pushed")
	if not (crowd.get("_parked") as Dictionary).has(parked):
		_fail("a solve dropped a valid parked key")
	crowd.call("note_asleep", false, parked)
	if (crowd.get("_parked") as Dictionary).has(parked):
		_fail("note_asleep(false) did not clear _parked")
	crowd.call("unregister", parked)

	# The wake budget is eight bodies on one physics frame, then the next frame opens it again.
	var slots := 0
	for i in 9:
		if bool(crowd.call("take_wake_slot")):
			slots += 1
	if slots != 8:
		_fail("take_wake_slot handed out %d slots, expected 8" % slots)
	await physics_frame
	if not bool(crowd.call("take_wake_slot")):
		_fail("take_wake_slot did not reset on the next physics frame")

	# The shared poll resolves the player, the eye point (its own method, else its position) and
	# the dropped-items node; the player is also appended LAST to the solve and pushed once.
	var scene := Node.new()
	root.add_child(scene)
	current_scene = scene
	var player := Node3D.new()
	player.name = "Player"
	player.position = bases[0] + Vector3(0.2, 0.0, 0.0)
	var stub := GDScript.new()
	stub.source_code = "extends Node3D\nvar last_push := Vector3.ZERO\nfunc push(v): last_push += v\n"
	if stub.reload() != OK:
		_fail("player stub did not compile")
	player.set_script(stub)
	scene.add_child(player)
	var items := Node.new()
	items.name = "DroppedItems"
	root.add_child(items)
	await physics_frame
	crowd.call("poll_tick")
	if crowd.get("poll_player") != player:
		_fail("poll_player did not resolve the scene player")
	if crowd.get("poll_eyes") != player.global_position:
		_fail("poll_eyes did not fall back to the player position")
	if crowd.get("poll_items") != items:
		_fail("poll_items did not resolve the root DroppedItems")

	# The player is the last position; build the same call by hand and compare every delta, so a
	# solve that put the player first (or pushed a different body) cannot pass on non-zero alone.
	var player_bodies: Array[MobBody] = []
	var p_positions := PackedVector3Array()
	for i in COUNT:
		if i == 1:
			continue
		player_bodies.append(sims[i])
		p_positions.push_back(bases[i])
	p_positions.push_back(player.global_position)
	var p_sizes := PackedVector3Array()
	for i in p_positions.size():
		p_sizes.push_back(BODY)
	var p_expected := Bodies.push_pairs(p_positions, p_sizes)
	if p_expected.size() != p_positions.size():
		_fail("player push_pairs answered %d deltas" % p_expected.size())
	for i in COUNT:
		sims[i].reset(bases[i])
	crowd.call("_solve")
	for i in player_bodies.size():
		if player_bodies[i].get_velocity().distance_to(p_expected[i]) > 0.00001:
			_fail("player-last body %d moved %s, expected %s" % [i, player_bodies[i].get_velocity(), p_expected[i]])
	var player_delta: Vector3 = player.get("last_push")
	if player_delta.distance_to(p_expected[p_expected.size() - 1]) > 0.00001:
		_fail("player pushed %s, expected last delta %s" % [player_delta, p_expected[p_expected.size() - 1]])

	print("PROBE mob_crowd parked/removed/wake/poll checks=%s" % ("ok" if ok else "FAILED"))
	quit(0 if ok else 1)
