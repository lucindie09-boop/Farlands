extends SceneTree
## Prints the first-person arm's screen-space bounds in the real game, so the V1
## client's viewmodel can be compared number-for-number.
## Run: probes/run_probe.sh probes/probe_viewmodel_bounds.gd


func _initialize() -> void:
	_run()


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	for i in 90:
		await process_frame

	var player: Node = main.get_node_or_null("Player")
	var vm: Node3D = main.get_node_or_null("Player/Camera3D/Viewmodel")
	var cam: Camera3D = main.get_node_or_null("Player/Camera3D")
	if player == null or vm == null or cam == null:
		print("PROBE FAIL: missing Player/Viewmodel/Camera3D")
		quit(1)
		return

	var hand: Node3D = vm.get_child(0) as Node3D
	var arm_root: Node3D = hand.get_node_or_null("ArmRoot") as Node3D
	var pivot: Node3D = arm_root.get_child(0) as Node3D if arm_root != null and arm_root.get_child_count() > 0 else null
	var arm: MeshInstance3D = pivot.get_child(0) as MeshInstance3D if pivot != null and pivot.get_child_count() > 0 else null
	if arm == null:
		print("PROBE FAIL: arm mesh not found")
		quit(1)
		return

	print("PROBE cam fov %.3f near %.3f far %.1f size %s" % [cam.fov, cam.near, cam.far, cam.get_viewport().get_visible_rect().size])
	print("PROBE hand pos %s rot %s" % [hand.position, hand.rotation])
	print("PROBE arm_root pos %s" % [arm_root.position])
	print("PROBE pivot basis x %s y %s z %s" % [pivot.basis.x, pivot.basis.y, pivot.basis.z])
	print("PROBE arm pos %s scale %s" % [arm.position, arm.scale])
	print("PROBE arm global %s" % [arm.global_transform])

	var arrays := (arm.mesh as ArrayMesh).surface_get_arrays(0)
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var xf := arm.global_transform
	var cam_xf := cam.global_transform
	var min_s := Vector2(INF, INF)
	var max_s := Vector2(-INF, -INF)
	var min_v := Vector3(INF, INF, INF)
	var max_v := Vector3(-INF, -INF, -INF)
	for v in verts:
		var world: Vector3 = xf * v
		var view: Vector3 = cam_xf.affine_inverse() * world
		min_v = min_v.min(view)
		max_v = max_v.max(view)
		var ndc := cam.unproject_position(world)
		min_s = min_s.min(ndc)
		max_s = max_s.max(ndc)
	print("PROBE arm view-space min %s max %s" % [min_v, max_v])
	print("PROBE arm screen px min %s max %s (viewport %s)" % [min_s, max_s, cam.get_viewport().get_visible_rect().size])
	quit(0)
