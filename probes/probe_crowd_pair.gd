extends SceneTree
## Headless check that two crowds of one rig keep their own clocks and their own pose.
##
## The goblin's and the zombie's pose tables are ONE rig: the key is the rig's joint paths and
## rest rotations (`goblin_model`), and a zombie's boxes rest in the same place as a goblin's, so
## the two crowds read the same baked clips on purpose. What must NOT be shared is one slot's
## state — its clocks, its eased light, its neck and the hand ids it has seen — and it used to
## sit in the tables, which are keyed by the rig: slot 0 of the zombie's crowd and slot 0 of the
## goblin's crowd were the same state, so each frame reset the other's model id, and neither
## crowd ever animated. A player spawning a hundred zombies and then a hundred goblins saw both
## stands still.
##
## Three things are held, the first two of them through the batch's own readbacks
## (`Bodies.pose_written`/`pose_quat`, the pose store the draw composes from):
##
##   - both crowds are POSED: one arm of each is written, away from its rest, and turns as the
##     idle clip breathes — the pose itself, not the invariant behind it;
##   - the second crowd starts exactly one slot state per body ONCE and then nothing
##     (`Bodies.pose_resets`), where resetting every frame is the bug;
##   - a freed body's slot, taken by another, starts exactly one more state — the other half of
##     the reset rule, which nothing would notice if it were not exercised.
##
## Needs the real world and generated ground, like `probe_goblin_loot`.
##
##   probes/probe_crowd_pair.gd  (Godot --headless --path <project> --script res://probes/probe_crowd_pair.gd)

const CROWD := 100
## The idle clip's arm is 3.4 degrees at most, so `dot` this close to 1 is the rest pose.
const REST_DOT := 0.999999

var ok := true


func _initialize() -> void:
	_run()


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _frames(n: int) -> void:
	for i in range(n):
		await process_frame


## One body's `arm` as the pose wrote it, or the ZERO quaternion when it did not write it.
func _arm(body: Node3D) -> Quaternion:
	if body == null or not is_instance_valid(body):
		return Quaternion(0.0, 0.0, 0.0, 0.0)
	var model := body.get_node_or_null("Model") as Node3D
	if model == null:
		return Quaternion(0.0, 0.0, 0.0, 0.0)
	var batch = model.get("_batch")
	var slot := int(model.get("_batch_slot"))
	if batch == null or not is_instance_valid(batch) or slot < 0:
		return Quaternion(0.0, 0.0, 0.0, 0.0)
	var order: PackedStringArray = batch.call("part_order")
	var part := order.find("arm")
	var id: int = (batch as Node).get_instance_id()
	if not Bodies.pose_written(id, slot, part):
		return Quaternion(0.0, 0.0, 0.0, 0.0)
	return Bodies.pose_quat(id, slot, part)


## A written pose that is off its rest: `dot` against the identity.
func _posed(q: Quaternion) -> bool:
	if q.length() < 0.5:
		return false
	return absf(q.dot(Quaternion(0.0, 0.0, 0.0, 1.0))) < REST_DOT


## The poses, sampled four times over thirty frames.
func _moves(body: Node3D) -> void:
	var poses: Array[Quaternion] = []
	for i in range(4):
		poses.append(_arm(body))
		await _frames(10)
	for q in poses:
		if not _posed(q):
			_fail("a %s's arm was not posed (%s)" % [body.name, str(q)])
			return
	var still := true
	for i in range(1, poses.size()):
		if poses[i] != poses[i - 1]:
			still = false
	if still:
		_fail("a %s's arm never moved: the clip is not breathing" % body.name)


func _run() -> void:
	root.add_child((load("res://Main.tscn") as PackedScene).instantiate())
	var main: Node = root.get_child(root.get_child_count() - 1)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	if player == null:
		_fail("the world has no Player")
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
	if first != CROWD:
		_fail("the zombie crowd started %d slot states, not one a body" % first)
	await _frames(30)
	if int(Bodies.pose_resets()) != first:
		_fail("the zombie crowd kept resetting its own slots: %d -> %d in thirty frames"
			% [first, int(Bodies.pose_resets())])
	var zombie := _sample("zombie")
	if zombie == null:
		_fail("the zombie crowd has no body to read")
		quit(1)
		return
	if int(tool.call("spawn_many", CROWD, "goblin")) != CROWD:
		_fail("only some of the %d goblins spawned" % CROWD)
		quit(1)
		return
	await _frames(30)
	var both := int(Bodies.pose_resets())
	if both - first != CROWD:
		_fail("the goblin crowd started %d slot states, not one a body (%d -> %d)"
			% [both - first, first, both])
	await _frames(30)
	if int(Bodies.pose_resets()) != both:
		_fail("two crowds reset each other's slots: %d -> %d in thirty frames"
			% [both, int(Bodies.pose_resets())])
	await _moves(zombie)
	var goblin := _sample("goblin")
	if goblin == null:
		_fail("the goblin crowd has no body to read")
		quit(1)
		return
	await _moves(goblin)
	# The other half of the guard: a body leaving clears its slot's state once (the slot belongs
	# to nobody), and the body that takes the slot starts one more -- two states, neither of them
	# the dead body's cached sim.
	var before := int(Bodies.pose_resets())
	var where := goblin.global_position
	var yaw := goblin.global_rotation.y
	goblin.queue_free()
	await _frames(3)
	var again := tool.call("_make_mob", main, where, yaw, "goblin") as Node3D
	if again == null:
		_fail("the slot's body was not spawned again")
		quit(1)
		return
	await _frames(30)
	var reused := int(Bodies.pose_resets())
	if reused - before != 2:
		_fail("a freed slot took %d states, not two: cleared and started (%d -> %d)"
			% [reused - before, before, reused])
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)


func _sample(mob: String) -> Node3D:
	var found := get_nodes_in_group(mob)
	return found[0] as Node3D if not found.is_empty() else null
