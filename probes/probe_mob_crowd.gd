extends SceneTree
## The native MobCrowd's own behaviour, without a crowd of goblins around it.
##
## The swarm probe prices the node in the world; this one pins the wiring that a future change
## could break silently: registration order, the exact `Bodies.push_pairs` answer, the parked-body
## skip, a removed body, the empty-set clamp and the eight wake slots a frame.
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

	# Removing a body takes it out of the solve, not just out of the array.
	for i in COUNT:
		sims[i].reset(bases[i])
	crowd.call("unregister", sims[1])
	crowd.call("_solve")
	if sims[1].get_velocity() != Vector3.ZERO:
		_fail("unregistered body was pushed")

	# The wake budget is eight bodies on one physics frame, then the next frame opens it again.
	var slots := 0
	for i in 9:
		if bool(crowd.call("take_wake_slot")):
			slots += 1
	if slots != 8:
		_fail("take_wake_slot handed out %d slots, expected 8" % slots)

	crowd.call("poll_tick")
	if crowd.get("poll_player") != null:
		_fail("poll_player found a player in an empty scene")
	if crowd.get("poll_eyes") != Vector3.ZERO:
		_fail("poll_eyes was not zero without a player")

	print("PROBE mob_crowd parked/removed/wake/poll checks=%s" % ("ok" if ok else "FAILED"))
	quit(0 if ok else 1)
