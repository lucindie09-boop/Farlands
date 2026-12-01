extends SceneTree
## The first-person hand's rig, as nodes and numbers.
##
## `probe_items.gd` pins the resting positions and the swap rule, and
## `probe_item_light_smooth.gd` pins the light pushed onto the item and arm. What no
## probe held before is the tree those hang off and the arm's own pose: the glb part
## under a shoulder pivot, the pivot's vanilla matrix with the F12 deltas composed over
## it, the item's seat down the swing pivot, and the two weights `swung` carries.
##
## Run: probes/run_probe.sh probes/probe_viewmodel_rig.gd

const ARM_SCALE := 0.05625 * 1.17
const ARM_DOWN := Vector3(0, -12.0, 0) * 0.05625
const ITEM_Z_AT_REST := 422.0      # the ITEM resting position's Z (docs/gui-notes.md)
const HUD_ROT_X := -10.0           # the arm's default F12 delta, negated as _update_arm_rotation applies it
const HUD_ROT_Y := -16.0

var _failures := 0


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-56s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	for i in 30:
		await process_frame

	var player: Node = main.get_node_or_null("Player")
	var vm: Node3D = main.get_node_or_null("Player/Camera3D/Viewmodel")
	if player == null or vm == null:
		print("PROBE FAIL: no Player or Player/Camera3D/Viewmodel")
		quit(1)
		return

	# --- the arm's chain -------------------------------------------------------
	var hand: Node3D = vm.get_child(0) as Node3D
	var arm_root: Node3D = hand.get_node_or_null("ArmRoot") as Node3D
	# The pivot is the script's own unnamed Node3D, so it is ArmRoot's first child.
	var pivot: Node3D = arm_root.get_child(0) as Node3D if arm_root != null and arm_root.get_child_count() > 0 else null
	var arm: Node3D = pivot.get_child(0) as Node3D if pivot != null and pivot.get_child_count() > 0 else null
	_ok("arm: hand -> ArmRoot -> pivot -> the glb part",
		hand != null and arm_root != null and pivot != null and arm is MeshInstance3D,
		"%s / %s / %s" % [hand, arm_root, pivot])
	if arm == null:
		quit(1)
		return
	_ok("arm: centred on its shoulder joint at the scaled seat",
		arm.position.is_equal_approx(ARM_DOWN) and arm.scale.is_equal_approx(Vector3.ONE * ARM_SCALE),
		"pos %s scale %s" % [arm.position, arm.scale])
	var arm_mesh := arm as MeshInstance3D
	_ok("arm: an unshaded viewmodel mesh that casts no shadow",
		arm_mesh.mesh != null and arm_mesh.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			and arm_mesh.get_surface_override_material(0) is ShaderMaterial,
		"mesh %s, %d surface(s)" % [arm_mesh.mesh != null, arm_mesh.mesh.get_surface_count() if arm_mesh.mesh != null else -1])

	# The pivot is vanilla's matrix with the HUD's default deltas composed over it, in
	# the order _update_arm_rotation applies them: about X by -rot.x, then Y by +rot.y.
	var want := Basis(Vector3(-0.3679, -0.7333, -0.5717),
		Vector3(0.3336, 0.4698, -0.8173), Vector3(0.8679, -0.4915, 0.0717))
	want = want.rotated(Vector3.RIGHT, deg_to_rad(HUD_ROT_X))
	want = want.rotated(Vector3.UP, deg_to_rad(HUD_ROT_Y))
	_ok("arm: the pivot is MC_ARM_BASIS with the HUD deltas over it",
		pivot.basis.is_equal_approx(want),
		"%s vs %s" % [pivot.basis, want])

	# --- the item's seat -------------------------------------------------------
	var swing: Node3D = hand.get_node_or_null("SwingPivot") as Node3D
	var item_root: Node3D = swing.get_node_or_null("ItemRoot") as Node3D if swing != null else null
	var var45: Node3D = item_root.get_child(0) as Node3D if item_root != null and item_root.get_child_count() > 0 else null
	var scale04: Node3D = var45.get_child(0) as Node3D if var45 != null and var45.get_child_count() > 0 else null
	var seat: Node3D = scale04.get_child(0) as Node3D if scale04 != null and scale04.get_child_count() > 0 else null
	_ok("item: SwingPivot -> ItemRoot -> 45 deg yaw -> 0.4 scale -> seat",
		swing != null and item_root != null and var45 != null and scale04 != null and seat != null
			and is_equal_approx(var45.rotation_degrees.y, 45.0)
			and scale04.scale.is_equal_approx(Vector3.ONE * 0.4),
		"%s / %s / yaw %.1f / scale %.2f" % [swing, item_root, var45.rotation_degrees.y if var45 != null else 0.0,
			scale04.scale.x if scale04 != null else 0.0])
	var item: MeshInstance3D = seat.get_child(0) as MeshInstance3D if seat != null and seat.get_child_count() > 0 else null
	_ok("item: one unshaded mesh, no shadow, seeded from the hotbar",
		item != null and item.mesh != null and item.material_override is ShaderMaterial
			and item.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_OFF and item.visible,
		"mesh %s visible %s" % [item.mesh != null if item != null else false,
			item.visible if item != null else false])
	if item == null:
		quit(1)
		return

	# The resting item sits at its own pose: the ITEM entry's scale, and the Z the pose
	# names (the punch's s is 0 here, so the transform is the rest pose exactly). The
	# boot hotbar holds blocks, so an item is selected first and the equip is allowed to
	# finish; a block wears the BLOCK pose instead and would answer 0.83 / 0.
	var slot: int = player.get_selected_hotbar_slot()
	player.set_hotbar_slot(slot, BlockTextures.get_block_id_by_name("stick"), 1)
	for i in 40:
		await process_frame
	var poses: Dictionary = vm.get("_item_poses")
	var item_pose: Dictionary = poses["ITEM"]
	_ok("item: at rest it wears the ITEM scale and Z",
		is_equal_approx(seat.scale.x, float(item_pose["scale"]))
			and absf(seat.rotation_degrees.z - float(item_pose["rot"].z)) < 0.01,
		"scale %.3f (want %.3f), Z %.3f (want %.3f)"
			% [seat.scale.x, item_pose["scale"], seat.rotation_degrees.z, item_pose["rot"].z])

	# --- the swing's two weights, in order --------------------------------------
	var seen: Array[float] = []
	vm.swung.connect(func(strength: float) -> void: seen.append(strength))
	vm.punch()
	_ok("punch: the swing starts at 1 and announces 1.0",
		absf(vm._swing - 1.0) < 1e-6 and seen.size() == 1 and absf(seen[0] - 1.0) < 1e-6,
		"swing %.3f, saw %s" % [vm._swing, seen])
	await process_frame
	vm.place()
	_ok("place: the weaker stroke starts its own clock and announces 0.75",
		absf(vm._swing_place - 1.0) < 1e-6 and seen.size() == 2 and absf(seen[1] - 0.75) < 1e-6,
		"place %.3f, saw %s" % [vm._swing_place, seen])
	await process_frame
	_ok("the clock runs: both timers fall at 1 / 0.225 s",
		vm._swing < 1.0 and vm._swing_place < 1.0,
		"swing %.3f, place %.3f" % [vm._swing, vm._swing_place])

	# --- first person only ------------------------------------------------------
	player.set_third_person(true)
	await process_frame
	await process_frame
	var hidden: bool = not vm.visible
	player.set_third_person(false)
	await process_frame
	await process_frame
	_ok("visibility: third person hides the hand, first person shows it",
		hidden and vm.visible, "third person hidden %s, first person visible %s" % [hidden, vm.visible])

	print("PROBE viewmodel rig: %d failure(s)" % _failures)
	quit(0 if _failures == 0 else 1)
