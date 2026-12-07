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
## Next lever, if this line is picked up again: hide the far mode and the cloud
## layer (one node each), then re-run twice. If the counters match, this becomes a
## near-world geometry check; if they still differ, the probe is not worth the time
## and the handle swap should be judged by the benchmark and no_live_handles().

const SETTLE_FRAMES := 900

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
	root.add_child(scene)
	print("PROBE world_counters start settle=", SETTLE_FRAMES)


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
	if frames < SETTLE_FRAMES:
		return false
	if frames > SETTLE_FRAMES:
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
