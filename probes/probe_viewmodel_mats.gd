extends SceneTree
## Dumps the viewmodel's node transforms in CAMERA space, so the Vulkan port's
## matrices can be compared number for number. Run:
##   probes/run_probe.sh probes/probe_viewmodel_mats.gd
##
## Prints, for the arm chain and the held-item chain, each node's local transform
## and the composed view-space matrix (camera.global_transform^-1 * node.global).

var _failures := 0


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-56s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _xf(t: Transform3D) -> String:
	# basis rows then origin, 6 significant digits
	var b := t.basis
	return "org %.4f %.4f %.4f | x %.4f %.4f %.4f | y %.4f %.4f %.4f | z %.4f %.4f %.4f" % [
		t.origin.x, t.origin.y, t.origin.z,
		b.x.x, b.x.y, b.x.z, b.y.x, b.y.y, b.y.z, b.z.x, b.z.y, b.z.z]


func _local(n: Node3D, name: String) -> void:
	if n == null:
		print("MATS %s: MISSING" % name)
		return
	print("MATS %s local pos %s rot %s scale %s" % [name, n.position, n.rotation_degrees, n.scale])


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	for i in 30:
		await process_frame

	var player: Node = main.get_node_or_null("Player")
	var cam: Camera3D = main.get_node_or_null("Player/Camera3D")
	var vm: Node3D = main.get_node_or_null("Player/Camera3D/Viewmodel")
	if player == null or cam == null or vm == null:
		print("PROBE FAIL: no Player/Camera3D/Viewmodel")
		quit(1)
		return

	# Hold stone so the BLOCK pose is the drawn one, and let the equip finish.
	var slot := int(player.get_selected_hotbar_slot())
	var old_id := int(player.get_hotbar_slot_block_id(slot))
	var old_count := int(player.get_hotbar_slot_count(slot))
	player.set_hotbar_slot(slot, BlockTextures.get_block_id_by_name("stone"), 1)
	for i in 60:
		await process_frame

	var inv := cam.global_transform.affine_inverse()
	var hand: Node3D = vm.get_child(0)
	var arm_root: Node3D = hand.get_node_or_null("ArmRoot")
	var pivot: Node3D = arm_root.get_child(0) if arm_root != null else null
	var arm: Node3D = pivot.get_child(0) if pivot != null else null
	var swing: Node3D = hand.get_node_or_null("SwingPivot")
	var item_root: Node3D = swing.get_node_or_null("ItemRoot") if swing != null else null
	var var45: Node3D = item_root.get_child(0) if item_root != null else null
	var scale04: Node3D = var45.get_child(0) if var45 != null else null
	var seat: Node3D = scale04.get_child(0) if scale04 != null else null
	var item: Node3D = seat.get_child(0) if seat != null and seat.get_child_count() > 0 else null

	print("MATS cam global %s" % _xf(cam.global_transform))
	_local(hand, "hand_bob")
	_local(arm_root, "arm_root")
	_local(pivot, "arm_pivot")
	_local(arm, "arm_node")
	_local(swing, "swing_pivot")
	_local(item_root, "item_root")
	_local(var45, "var45")
	_local(scale04, "scale04")
	_local(seat, "seat")
	_local(item, "item")

	for pair in [["hand_bob", hand], ["arm_root", arm_root], ["arm_pivot", pivot],
			["arm_node", arm], ["swing_pivot", swing], ["item_root", item_root],
			["var45", var45], ["scale04", scale04], ["seat", seat], ["item", item]]:
		var n: Node3D = pair[1]
		if n == null:
			continue
		print("MATS view %s %s" % [pair[0], _xf(inv * n.global_transform)])

	# Restore the slot, as the rig probe does.
	player.set_hotbar_slot(slot, old_id, old_count)
	print("PROBE viewmodel mats: done")
	quit(0)
