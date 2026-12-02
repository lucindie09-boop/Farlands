extends SceneTree
## Headless check that two crowds of one rig keep their own clocks.
##
## The goblin's and the zombie's pose tables are ONE rig: the key is the rig's joint paths and
## rest rotations (`goblin_model`), and a zombie's boxes rest in the same place as a goblin's, so
## the two crowds read the same baked clips on purpose. What must NOT be shared is one slot's
## state -- its clocks, its eased light, its neck and the hand ids it has seen -- and it used to
## sit in the tables, which are keyed by the rig: slot 0 of the zombie's crowd and slot 0 of the
## goblin's crowd were the same state, so each frame reset the other's model id, and neither
## crowd ever animated. A player spawning a hundred zombies and then a hundred goblins saw both
## stands still.
##
## `Bodies.pose_resets()` counts the slot states started from scratch, one per body that lives in
## a slot. So the second crowd has to add exactly one per slot ONCE, and then nothing: a counter
## that keeps growing is the two crowds resetting each other again.
##
## Needs the real world and generated ground, like `probe_goblin_loot`.
##
##   probes/probe_crowd_pair.gd  (Godot --headless --path <project> --script res://probes/probe_crowd_pair.gd)

const CROWD := 100

var ok := true


func _initialize() -> void:
	_run()


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _frames(n: int) -> void:
	for i in range(n):
		await process_frame


func _run() -> void:
	if not ClassDB.class_has_method("Bodies", "pose_resets"):
		_fail("this build's Bodies has no pose_resets")
		quit(1)
		return
	root.add_child((load("res://Main.tscn") as PackedScene).instantiate())
	var main: Node = root.get_child(root.get_child_count() - 1)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	var chunks := main.get_node_or_null("ChunkManager")
	if player == null or chunks == null:
		_fail("the world has no Player or ChunkManager")
		quit(1)
		return
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	if not player.is_on_floor():
		_fail("the player never landed, so there is no ground to spawn on")
		quit(1)
		return
	var tool = load("res://scripts/goblin_spawn.gd").new()
	main.add_child(tool)
	var zombies := int(tool.call("spawn_many", CROWD, "zombie"))
	if zombies != CROWD:
		_fail("only %d of %d zombies spawned" % [zombies, CROWD])
		quit(1)
		return
	await _frames(30)
	var first := int(Bodies.pose_resets())
	if first < CROWD:
		_fail("the zombie crowd started %d slot states, not one a body" % first)
	await _frames(30)
	var idle := int(Bodies.pose_resets())
	if idle != first:
		_fail("the zombie crowd kept resetting its own slots: %d -> %d in thirty frames"
			% [first, idle])
	var goblins := int(tool.call("spawn_many", CROWD, "goblin"))
	if goblins != CROWD:
		_fail("only %d of %d goblins spawned" % [goblins, CROWD])
		quit(1)
		return
	await _frames(30)
	var both := int(Bodies.pose_resets())
	if both - first != CROWD:
		_fail("the goblin crowd started %d slot states, not one a body (%d -> %d)"
			% [both - first, first, both])
	await _frames(30)
	var settled := int(Bodies.pose_resets())
	if settled != both:
		_fail("two crowds reset each other's slots: %d -> %d in thirty frames"
			% [both, settled])
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)
