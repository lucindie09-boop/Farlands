extends SceneTree
## Whether a batched body's NATIVE pose pass is doing anything, and what.
##
## `Bodies.pose_crowd` fails silently by design: no tables for the rig, or a body that posed itself
## this frame, and it simply writes nothing -- which reads as a leg that stopped swinging. This
## drives goblins, forces the walk amount (the crowd's input, not the game's) and prints the numbers
## the pass is a function of, the pose it produced, and the same again on a body given a slot that
## an earlier body handed back.
##
##   probes/run_probe_shot.sh probes/probe_pose_pass.gd 180
##
## Progress goes to stderr, which is unbuffered: a hang still says how far it got.

const MODEL_SCRIPT := "res://scripts/goblin_model.gd"
const MODEL_PATH := "res://assets/models/Goblin.obj"


func _initialize() -> void:
	_run()


func _stage(label: String) -> void:
	printerr("POSE-STAGE ", label)


func _seconds(seconds: float) -> void:
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < seconds:
		await process_frame


func _goblin(main: Node, at: Vector3) -> Node3D:
	var body := Goblin.new()
	body.name = "Goblin"
	body.add_to_group("pose_clone")
	body.add_to_group("goblin")
	body.position = at
	main.add_child(body)
	var model := PlayerModel.new()
	model.name = "Model"
	model.set_script(load(MODEL_SCRIPT))
	model.set("source_mesh", load(MODEL_PATH) as Mesh)
	body.add_child(model)
	body.set("_max_health", 1000000.0)
	body.set("_health", 1000000.0)
	return body


## Forced walk amount for `frames`, printing what the pass did with it.
func _watch(body: Node3D, label: String, frames: int) -> void:
	var model := body.get_node_or_null("Model") as Node3D
	# The one thing that can make a slot look frozen: the batch drawing a different node.
	var batch := root.get_node_or_null("BodyBatch")
	var slot := int(model.get("_batch_slot"))
	var order: Array = batch.call("part_order")
	var leg_part := order.find("leg")
	var slot_nodes: Array = batch.get("_slot_nodes")
	var stored = slot_nodes[slot * order.size() + leg_part] if leg_part >= 0 else null
	# A batched body takes its part nodes out of the tree by design, so the node being
	# measured is the batch's own slot node, not a `find_child` that now resolves nothing.
	var leg := stored as Node3D
	if leg == null:
		leg = model.find_child("leg", true, false) as Node3D
	var rest: Quaternion = (model.get("_clip_rest") as Dictionary).get("leg", Quaternion.IDENTITY)
	var posed: int = Bodies.pose_crowd(String(batch.get("_pose_rig")), slot_nodes,
		batch.get("_slot_model"))
	print("PROBE %-6s slot=%d order=%d same_node=%s pose_return=%d slots=%d"
		% [label, slot, order.size(), str(stored == leg), posed, int(batch.call("used_slots"))])
	if posed <= 0 or stored != leg or leg == null:
		printerr("PROBE FAIL: the native pose pass wrote nothing to the slot's leg")
		quit(1)
		return
	# A batched body's parts are loose by design, so a pose is written into the batch's
	# PoseStore and the node itself keeps its rest. Put the leg back for one measurement,
	# seed the clock it reads, and make the pass write the node: that proves an actual
	# animated result rather than only the return count.
	model.call("_restore_part", "leg")
	model.set("_swing", 1.0)
	model.set("_run_time", 0.25)
	Bodies.pose_crowd(String(batch.get("_pose_rig")), slot_nodes, batch.get("_slot_model"))
	var posed_angle := rad_to_deg(rest.angle_to(leg.quaternion))
	print("PROBE %-6s restored_leg=%.3f deg" % [label, posed_angle])
	if posed_angle < 0.1:
		printerr("PROBE FAIL: the native pose pass left the restored leg at rest")
		quit(1)
		return
	for i in frames:
		model.set("_swing", 1.0)
		await process_frame
		print("PROBE %-6s %2d slot=%d native=%s posed=%s processing=%s swing=%.2f run=%.3f leg=%.1f deg"
			% [label, i, int(model.get("_batch_slot")), str(model.get("_pose_native")),
				str(model.get("_native_posed")), str(model.is_processing()),
				float(model.get("_swing")), float(model.get("_run_time")),
				rad_to_deg(rest.angle_to(leg.quaternion))])


func _run() -> void:
	_stage("boot")
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var main: Node = (load("res://Main.tscn") as PackedScene).instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	if player == null:
		print("PROBE FAIL: Main.tscn has no Player")
		quit(1)
		return
	var waited := 0
	while waited < 1200:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	_stage("first body")
	var first := _goblin(main, player.global_position + Vector3(0.0, 0.0, -3.0))
	await _seconds(1.5)
	var batch := root.get_node_or_null("BodyBatch")
	print("PROBE pose: batch=%s rig_len=%d" % [str(batch != null),
		String(batch.get("_pose_rig")).length() if batch != null else -1])
	await _watch(first, "fresh", 8)

	_stage("reused slot")
	first.queue_free()
	await _seconds(0.5)
	var bulk: Array[Node3D] = []
	for i in 6:
		bulk.append(_goblin(main, player.global_position + Vector3(float(i) * 0.8 - 2.0, 0.0, -8.0)))
	await _seconds(0.8)
	for i in 4:
		if is_instance_valid(bulk[i]):
			bulk[i].queue_free()
	await _seconds(0.5)
	var second := _goblin(main, player.global_position + Vector3(0.0, 0.0, -8.0))
	await _seconds(0.8)
	await _watch(second, "reuse", 6)
	quit(0)
