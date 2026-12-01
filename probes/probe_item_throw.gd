extends SceneTree
## What a throw actually is, as numbers: where the body starts, which way it goes and
## why it spins.
##
## `spawn()` is the only path a dropped item takes out of a hand, and no other probe
## asserts its arithmetic -- drop_swing checks the swing and the count, not the body.
## The three things pinned here are the ones a rewrite can silently turn:
##
##   * the start is the eye, SPAWN_DOWN below it and SPAWN_FORWARD along the aim;
##   * the throw is THROW_SPEED (within THROW_VARY) along the aim plus THROW_UP of
##     that speed straight up;
##   * the spin is not rolled: it is the lever arm `from - eye` crossed with the
##     velocity, over the lever's own squared length (floored at 0.04).
##
## Run: Godot --headless --path . --script res://probes/probe_item_throw.gd

const BLOCK := 1
const EYE := Vector3(100.0, 80.0, 100.0)
const DIR := Vector3(1.0, 0.0, 0.0)
const SPAWN_FORWARD := 0.45
const SPAWN_DOWN := 0.12
const THROW_SPEED := 6.0
const THROW_VARY := 0.20
const THROW_UP := 0.35

var ok := true


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _initialize() -> void:
	_run()


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_fail("no Main.tscn")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	var dropped := main.get_node_or_null("DroppedItems")
	if dropped == null:
		_fail("Main.tscn has no DroppedItems")
		quit(1)
		return
	for i in 30:
		await process_frame

	# No frame in between: `_process` would already have stepped the body (gravity and
	# damping), and this is about what spawn itself writes.
	dropped.call("spawn", BLOCK, 1, EYE, DIR)
	if dropped._items.size() != 1:
		_fail("the throw did not spawn (%d rows)" % dropped._items.size())
		quit(1)
		return
	var item: Dictionary = dropped._items[0]
	var from: Vector3 = item["position"]
	var vel: Vector3 = item["velocity"]
	var spin: Vector3 = item["spin"]
	var want_from := EYE + Vector3(0.0, -SPAWN_DOWN, 0.0) + DIR * SPAWN_FORWARD
	if from.distance_to(want_from) > 1e-4:
		_fail("the body started at %s, expected %s" % [str(from), str(want_from)])
	else:
		print("PROBE ok: the body starts at the hand's own offset")
	var speed := vel.x
	if speed < THROW_SPEED * (1.0 - THROW_VARY) - 1e-4 or speed > THROW_SPEED * (1.0 + THROW_VARY) + 1e-4:
		_fail("the throw's speed is %.3f, outside %.2f..%.2f"
			% [speed, THROW_SPEED * (1.0 - THROW_VARY), THROW_SPEED * (1.0 + THROW_VARY)])
	if absf(vel.y - speed * THROW_UP) > 1e-4 or absf(vel.z) > 1e-4:
		_fail("the throw's velocity %s is not %.2f along +x with %.2f up"
			% [str(vel), speed, speed * THROW_UP])
	else:
		print("PROBE ok: the throw is %.2f along the aim and %.2f up" % [speed, vel.y])
	var lever := from - EYE
	var want_spin := lever.cross(vel) / maxf(lever.length_squared(), 0.04)
	if spin.distance_to(want_spin) > 1e-4:
		_fail("the spin is %s, expected the lever arm's %s" % [str(spin), str(want_spin)])
	elif spin.length() < 0.5:
		_fail("the throw carries no spin at all (%.3f)" % spin.length())
	else:
		print("PROBE ok: the spin is the lever arm crossed with the throw (%.2f rad/s)" % spin.length())

	dropped.call("_remove", dropped._items.size() - 1)
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)
