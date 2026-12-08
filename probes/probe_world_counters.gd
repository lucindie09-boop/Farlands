extends SceneTree
## What the engine says it drew, instead of what the pixels look like.
##
## Runs WINDOWED. --headless has the dummy renderer, which reports nothing at all:
## that trap already cost a session (a "byte-identical" probe that compared two
## empty arrays and would have passed).
##
##   <godot> --path . --script res://probes/probe_world_counters.gd
##
## WHY: probes/probe_world_shot.gd hashes the viewport image and is NOT stable --
## two runs of the same save printed 203114844 and 1587358877 -- because the sky,
## the cloud layer, the water animator and the mobs all move on their own clocks,
## so a pixel hash drifts even when nothing in the render path changed. Freezing
## every one of those is a lot of switches.
##
## The counters are the narrower question the migration actually asks: does the
## same geometry still reach the GPU? Objects, primitives and draw calls are what
## the engine submitted, so they move if a surface, a material, a transform or a
## bounds call changed what gets drawn, and they do not move because a cloud is one
## pixel further along.
##
## Two runs must print identical counters before this is worth a baseline. If they
## do not, the drift is in what is submitted (visible sets, LOD choice, spawns) and
## SETTLE_FRAMES or a hidden-animating-nodes pass is the next lever -- see the
## MEASURED note below.
##
## MEASURED 2026-12-07: NOT trustworthy yet. Two runs each:
##   settle=240  objects=215 primitives=443960 draw_calls=127 mesh_nodes=20
##   settle=240  objects=199 primitives=406068 draw_calls=111 mesh_nodes=20
##   settle=900  objects=216 primitives=443962 draw_calls=127 mesh_nodes=20
##   settle=900  objects=200 primitives=406070 draw_calls=111 mesh_nodes=20
## The mesh-node count is identical in every run, so this is not the scene graph
## drifting: it is what the engine chose to SUBMIT. The difference is exactly 16
## objects and 16 draw calls in both pairs, with primitives differing by ~37,900 --
## one far-mode region's worth of tiles, which suggests the far reach's fill is not
## finished (or is not deterministic) at either settle length rather than a pixel
## drift. Settling longer moved the count by +1, so the remaining variance is not
## time-in-run.
##
## FINAL, 2026-12-08: the last lever was tried and the line is DROPPED. The probe
## now hides CloudLayer (Node3D.visible = false; the only node whose name matched
## "cloud" or "far" -- the far reach's own node is runtime-created and unnamed in
## Main.tscn) and reports what it hid, then set to eight runs across two settles:
##   settle=240  objects=215 primitives=443960 draw_calls=127 mesh_nodes=20
##   settle=240  objects=199 primitives=406068 draw_calls=111 mesh_nodes=20  (x3)
##   settle=900  objects=200 primitives=406070 draw_calls=111 mesh_nodes=20  (x3)
##   settle=900  objects=199 primitives=401956 draw_calls=110 mesh_nodes=20
## Two states, exactly 16 objects and 16 draw calls apart (~37,900 primitives): one
## far-mode region's tiles are present in one and absent in the other, and which
## way it lands is not a function of frames, because 240 and 900 both produce both.
## Hiding the cloud layer did not remove it, so the cloud was never the cause.
## The handle swap is therefore judged by bin/benchmark --check and the device's own
## no_live_handles() leak counter, not by a frame check. Do not tune this further.
##
## Run it anyway if the far reach changes: SEAM_SETTLE=<frames> overrides the settle.

var settle_frames := 900  # SEAM_SETTLE overrides it (the baseline script runs both)

var frames := 0
var scene: Node = null
var failed := false


func _initialize() -> void:
	var packed: PackedScene = load("res://Main.tscn")
	if packed == null:
		print("PROBE world_counters FAIL: Main.tscn did not load")
		failed = true
		quit(1)
		return
	scene = packed.instantiate()
	if scene == null:
		print("PROBE world_counters FAIL: Main.tscn did not instantiate")
		failed = true
		quit(1)
		return
	if OS.has_environment("SEAM_SETTLE"):
		settle_frames = int(OS.get_environment("SEAM_SETTLE"))
	root.add_child(scene)
	_hide_animating()
	print("PROBE world_counters start settle=", settle_frames)


func _hide_animating() -> void:
	# One lever, per the MEASURED note: the drift looked like one far-mode region's
	# worth of tiles (16 objects, 16 draw calls, ~37,900 primitives), so hide the
	# nodes that fill on their own clock and see whether the counters settle. Names
	# are matched case-insensitively on "cloud" and "far" rather than guessed from
	# the scene, because the far reach's node is created at runtime and has no
	# name in Main.tscn. The list is printed either way: a probe that hides the
	# wrong thing and then reports a stable number is worse than no probe.
	var hidden: Array[String] = []
	for node in scene.find_children("*", "Node", true, false):
		var lower := String(node.name).to_lower()
		if not (lower.contains("cloud") or lower.contains("far")):
			continue
		if node is Node3D:
			(node as Node3D).visible = false
			hidden.append(String(node.name))
		elif node is CanvasItem:
			(node as CanvasItem).visible = false
			hidden.append(String(node.name))
	print("PROBE world_counters hidden=", hidden)


func _mesh_instance_count() -> int:
	if scene == null:
		return 0
	# Node count, not drawn count: it is the cross-check. If the engine's object
	# count moves while this does not, the change is in culling or LOD choice
	# rather than in what was built.
	return scene.find_children("*", "MeshInstance3D", true, false).size()


func _process(_delta: float) -> bool:
	if failed:
		return true
	frames += 1
	if frames < settle_frames:
		return false
	if frames > settle_frames:
		return true  # already reported: hold the frame until quit lands

	var objects: int = RenderingServer.get_rendering_info(
		RenderingServer.RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME)
	var primitives: int = RenderingServer.get_rendering_info(
		RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME)
	var draw_calls: int = RenderingServer.get_rendering_info(
		RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME)
	var meshes: int = RenderingServer.get_rendering_info(
		RenderingServer.RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME)
	print("PROBE world_counters objects=%d primitives=%d draw_calls=%d mesh_nodes=%d" % [
		objects, primitives, draw_calls, _mesh_instance_count()])
	quit(0)
	return true
