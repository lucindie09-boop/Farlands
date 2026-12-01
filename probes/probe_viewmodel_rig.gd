extends SceneTree
## The first-person hand's rig, as nodes and numbers.
##
## `probe_items.gd` pins the resting positions and the swap rule, and
## `probe_item_light_smooth.gd` pins the light pushed onto the item and arm. This one
## holds the tree those hang off and everything the node does with it:
##
##   * the glb arm under a shoulder pivot at its scaled seat, the pivot's vanilla
##     matrix with the F12 deltas composed over it, and the sleeve's side UVs inverted
##     against a fresh copy of the glb (which the flip must leave untouched);
##   * the item's seat down the swing pivot (45-degree yaw, 0.4 scale) and its material;
##   * the rests: ITEM's own scale and Z for a sprite, the BLOCK pose for a block, a
##     slab's half height, and the two stair variants resolving to the one remapped mesh;
##   * the three player-signal wires (block_placed and crafting_table_used start the
##     place stroke, item_swapped the full punch) and the F12 panel's own input path
##     (B cycles only while it is open, S edits ITEM2 and not ITEM, release does nothing);
##   * both `swung` weights in order, the timers falling, and first person only.
##
## It selects blocks and items in one hotbar slot, so it saves that slot first and
## writes it back before quitting -- a probe may not leave the player holding something
## else. Run: probes/run_probe.sh probes/probe_viewmodel_rig.gd

const ARM_SCALE := 0.05625 * 1.17
const ARM_DOWN := Vector3(0, -12.0, 0) * 0.05625
const ITEM_Z_AT_REST := 422.0      # the ITEM resting position's Z (docs/gui-notes.md)
const BLOCK_SCALE := 0.83
const BLOCK_REST := Vector3(0, -7, 0)
const HUD_ROT_X := -10.0           # the arm's default F12 delta, negated as applied
const HUD_ROT_Y := -16.0
const EQUIP_FRAMES := 40           # 0.25 s of equip at 60 fps, with room to spare

var _failures := 0
var _player: Node = null
var _slot := -1
var _old_id := 0
var _old_count := 0


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-56s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _key(code: Key, pressed := true) -> InputEventKey:
	var event := InputEventKey.new()
	event.keycode = code
	event.pressed = pressed
	return event


func _select(id: int) -> void:
	_player.set_hotbar_slot(_slot, id, 1)
	for i in EQUIP_FRAMES:
		await process_frame


## Writes the slot back before quitting, whatever the checks said.
func _finish(code: int) -> void:
	if _player != null and _slot >= 0:
		_player.set_hotbar_slot(_slot, _old_id, _old_count)
		var back := int(_player.get_hotbar_slot_block_id(_slot))
		var back_count := int(_player.get_hotbar_slot_count(_slot))
		_ok("slot: the probe put the selected slot back",
			back == _old_id and back_count == _old_count,
			"id %d x%d (was %d x%d)" % [back, back_count, _old_id, _old_count])
	print("PROBE viewmodel rig: %d failure(s)" % _failures)
	quit(1 if _failures else code)


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	for i in 30:
		await process_frame

	_player = main.get_node_or_null("Player")
	var vm: Node3D = main.get_node_or_null("Player/Camera3D/Viewmodel")
	if _player == null or vm == null:
		print("PROBE FAIL: no Player or Player/Camera3D/Viewmodel")
		_finish(1)
		return
	_slot = int(_player.get_selected_hotbar_slot())
	_old_id = int(_player.get_hotbar_slot_block_id(_slot))
	_old_count = int(_player.get_hotbar_slot_count(_slot))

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
		_finish(1)
		return
	_ok("arm: centred on its shoulder joint at the scaled seat",
		arm.position.is_equal_approx(ARM_DOWN) and arm.scale.is_equal_approx(Vector3.ONE * ARM_SCALE),
		"pos %s scale %s" % [arm.position, arm.scale])
	var arm_mesh := arm as MeshInstance3D
	var arm_material := arm_mesh.get_surface_override_material(0) as ShaderMaterial
	_ok("arm: an unshaded viewmodel mesh that casts no shadow",
		arm_mesh.mesh != null and arm_mesh.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			and arm_material != null and arm_material.shader != null,
		"mesh %s, shader %s" % [arm_mesh.mesh != null, arm_material.shader if arm_material != null else null])

	# The pivot is vanilla's matrix with the HUD's default deltas composed over it, in
	# the order _update_arm_rotation applies them: about X by -rot.x, then Y by +rot.y.
	var want := Basis(Vector3(-0.3679, -0.7333, -0.5717),
		Vector3(0.3336, 0.4698, -0.8173), Vector3(0.8679, -0.4915, 0.0717))
	want = want.rotated(Vector3.RIGHT, deg_to_rad(HUD_ROT_X))
	want = want.rotated(Vector3.UP, deg_to_rad(HUD_ROT_Y))
	_ok("arm: the pivot is MC_ARM_BASIS with the HUD deltas over it",
		pivot.basis.is_equal_approx(want),
		"%s vs %s" % [pivot.basis, want])

	# The sleeve's UV fix, against the glb's own mesh: every SIDE vertex has its V
	# mirrored about 52/64, every vertex's U untouched, and the source mesh not edited.
	var glb: PackedScene = load("res://assets/models/player.glb")
	var bare: Node = glb.instantiate()
	var bare_arm := bare.get_child(3) as MeshInstance3D
	var src_mesh := bare_arm.mesh as ArrayMesh
	var src := src_mesh.surface_get_arrays(0)
	var src_uvs: PackedVector2Array = src[Mesh.ARRAY_TEX_UV]
	var src_normals: PackedVector3Array = src[Mesh.ARRAY_NORMAL]
	var out := (arm_mesh.mesh as ArrayMesh).surface_get_arrays(0)
	var out_uvs: PackedVector2Array = out[Mesh.ARRAY_TEX_UV]
	var sides := 0
	var sides_ok := src_uvs.size() == out_uvs.size()
	for i in src_uvs.size():
		if absf(src_normals[i].y) > 0.5:
			continue
		sides += 1
		if absf(out_uvs[i].y - (52.0 / 64.0 - src_uvs[i].y)) > 1e-5 \
				or absf(out_uvs[i].x - src_uvs[i].x) > 1e-5:
			sides_ok = false
	# ... and the top and bottom faces exchange UVs: a top vertex wears the UV of the
	# bottom vertex at the same XZ, and the other way round (the script's last-wins map).
	var src_verts: PackedVector3Array = src[Mesh.ARRAY_VERTEX]
	var top_to_bottom := {}
	var bottom_to_top := {}
	for i in src_uvs.size():
		var key := Vector2(snappedf(src_verts[i].x, 0.0001), snappedf(src_verts[i].z, 0.0001))
		if src_normals[i].y > 0.5:
			top_to_bottom[key] = src_uvs[i]
		elif src_normals[i].y < -0.5:
			bottom_to_top[key] = src_uvs[i]
	var swapped := 0
	var swap_ok := true
	for i in src_uvs.size():
		var key := Vector2(snappedf(src_verts[i].x, 0.0001), snappedf(src_verts[i].z, 0.0001))
		var want_uv: Variant = null
		if src_normals[i].y > 0.5:
			want_uv = bottom_to_top.get(key)
		elif src_normals[i].y < -0.5:
			want_uv = top_to_bottom.get(key)
		if want_uv == null:
			continue
		swapped += 1
		if out_uvs[i].distance_to(want_uv) > 1e-5:
			swap_ok = false
	bare.queue_free()
	_ok("arm: the sleeve's side UVs are inverted, the glb's mesh untouched",
		sides > 0 and sides_ok and src_mesh != arm_mesh.mesh,
		"%d side vertex/vertices, mirrored %s, mesh replaced %s"
			% [sides, sides_ok, src_mesh != arm_mesh.mesh])
	_ok("arm: the top and bottom faces' UVs are exchanged",
		swapped > 0 and swap_ok, "%d face vertex/vertices, exchanged %s" % [swapped, swap_ok])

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
	if seat == null:
		_finish(1)
		return
	var item: MeshInstance3D = seat.get_child(0) as MeshInstance3D if seat.get_child_count() > 0 else null
	var item_material := item.material_override as ShaderMaterial if item != null else null
	_ok("item: one unshaded mesh, no shadow, seeded from the hotbar",
		item != null and item.mesh != null and item_material != null
			and item_material.shader != null
			and item.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_OFF and item.visible,
		"mesh %s visible %s" % [item.mesh != null if item != null else false,
			item.visible if item != null else false])
	if item == null:
		_finish(1)
		return

	# A sprite at rest wears ITEM's own scale and Z (the punch's s is 0 here, so the
	# transform is the rest pose exactly).
	await _select(BlockTextures.get_block_id_by_name("stick"))
	var poses: Dictionary = vm.get("_item_poses")
	var item_pose: Dictionary = poses["ITEM"]
	_ok("item: at rest it wears the ITEM scale and Z",
		is_equal_approx(seat.scale.x, float(item_pose["scale"]))
			and absf(float(item_pose["rot"].z) - ITEM_Z_AT_REST) < 0.01
			and absf(seat.rotation_degrees.z - ITEM_Z_AT_REST) < 0.01,
		"scale %.3f (want %.3f), Z %.3f (want %.3f)"
			% [seat.scale.x, item_pose["scale"], seat.rotation_degrees.z, ITEM_Z_AT_REST])

	# A block wears the BLOCK pose, and a slab and a stair keep their own shapes.
	await _select(BlockTextures.get_block_id_by_name("stone"))
	_ok("block: at rest it wears the BLOCK scale and rotation",
		is_equal_approx(seat.scale.x, BLOCK_SCALE)
			and seat.rotation_degrees.is_equal_approx(BLOCK_REST),
		"scale %.3f (want %.2f), rot %s (want %s)"
			% [seat.scale.x, BLOCK_SCALE, seat.rotation_degrees, BLOCK_REST])
	await _select(BlockTextures.get_block_id_by_name("stone_slab"))
	var slab_height := (item.mesh as Mesh).get_aabb().size.y
	_ok("block: a slab is drawn half a block tall", absf(slab_height - 0.5) < 0.01,
		"aabb height %.3f" % slab_height)
	await _select(BlockTextures.get_block_id_by_name("stone_stairs"))
	var stairs := item.mesh
	await _select(BlockTextures.get_block_id_by_name("stone_stairs_e"))
	_ok("block: north and east stairs resolve to the one remapped mesh",
		stairs != null and item.mesh == stairs,
		"north %s, east %s" % [stairs, item.mesh])

	# --- the wires: the player's two place signals and the swap -------------------
	await _select(BlockTextures.get_block_id_by_name("stone"))
	_player.emit_signal("block_placed")
	_ok("wire: block_placed starts the place stroke",
		absf(vm._swing_place - 1.0) < 1e-6, "place %.3f" % vm._swing_place)
	_player.emit_signal("crafting_table_used")
	_ok("wire: crafting_table_used starts the place stroke too",
		absf(vm._swing_place - 1.0) < 1e-6, "place %.3f" % vm._swing_place)
	_player.emit_signal("item_swapped", _slot)
	_ok("wire: item_swapped is the FULL punch",
		absf(vm._swing - 1.0) < 1e-6 and absf(vm._swing_place - 1.0) < 1e-6,
		"swing %.3f, place %.3f" % [vm._swing, vm._swing_place])

	# --- the F12 panel's own input path ------------------------------------------
	var hud := vm.get_node_or_null("ArmAdjustmentHUD") as Control
	vm.inject_input(_key(KEY_B))  # hidden: B must do nothing
	var hidden_mode: String = vm._adjustment_mode
	vm.inject_input(_key(KEY_F12))
	var shown := hud != null and hud.visible
	vm.inject_input(_key(KEY_B))  # ARM -> BLOCK
	var after_b: String = vm._adjustment_mode
	vm.inject_input(_key(KEY_B))
	vm.inject_input(_key(KEY_B))  # ... -> ITEM -> ITEM2
	var mode: String = vm._adjustment_mode
	var before_item2: Vector3 = poses["ITEM2"]["rot"]
	var before_item: Vector3 = poses["ITEM"]["rot"]
	vm.inject_input(_key(KEY_S))
	var after_edit: Vector3 = poses["ITEM2"]["rot"]
	var item_after_edit: Vector3 = poses["ITEM"]["rot"]
	vm.inject_input(_key(KEY_S, false))  # a release must not edit
	var after_release: Vector3 = poses["ITEM2"]["rot"]
	vm.inject_input(_key(KEY_F12))
	_ok("input: B needs the panel, B cycles, S edits ITEM2 only, release is silent",
		hidden_mode == "ARM" and shown and after_b == "BLOCK" and mode == "ITEM2"
			and after_edit == before_item2 + Vector3(0, 0, 5)
			and item_after_edit == before_item and after_release == after_edit
			and hud != null and not hud.visible,
		"hidden %s, shown %s, B %s, mode %s, ITEM2 %s -> %s"
			% [hidden_mode, shown, after_b, mode, before_item2, after_edit])

	# --- the swing's two weights, in order --------------------------------------
	var seen: Array[float] = []
	vm.swung.connect(func(strength: float) -> void: seen.append(strength))
	vm.punch()
	_ok("punch: the swing starts at 1 and announces 1.0",
		absf(vm._swing - 1.0) < 1e-6 and seen.size() >= 1 and absf(seen[-1] - 1.0) < 1e-6,
		"swing %.3f, last %s" % [vm._swing, seen[-1] if seen.size() > 0 else "-"])
	await process_frame
	vm.place()
	_ok("place: the weaker stroke starts its own clock and announces 0.75",
		absf(vm._swing_place - 1.0) < 1e-6 and seen.size() >= 2 and absf(seen[-1] - 0.75) < 1e-6,
		"place %.3f, last %.3f" % [vm._swing_place, seen[-1] if seen.size() > 0 else -1.0])
	await process_frame
	_ok("the clock runs: both timers fall at 1 / 0.225 s",
		vm._swing < 1.0 and vm._swing_place < 1.0,
		"swing %.3f, place %.3f" % [vm._swing, vm._swing_place])

	# --- first person only ------------------------------------------------------
	_player.set_third_person(true)
	await process_frame
	await process_frame
	var hidden: bool = not vm.visible
	_player.set_third_person(false)
	await process_frame
	await process_frame
	_ok("visibility: third person hides the hand, first person shows it",
		hidden and vm.visible, "third person hidden %s, first person visible %s" % [hidden, vm.visible])

	_finish(0)
