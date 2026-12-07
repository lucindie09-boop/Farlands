extends SceneTree
## Headless frame-slice probe: what a frame in Main.tscn is actually made of.
##
## Godot 4 has no script-time monitor (TIME_SCRIPT was removed), so the GDScript
## rows are measured by DIFFERENCE over three identical windows of frames:
##
##   A  everything running (the game's real frame)
##   B  every GDScript node's process disabled (native nodes untouched)
##   C  only the six autoloads' process disabled
##
##   all GDScript  = A - B
##   the autoloads = A - C
##
## The renderer and our own C++ frame come from the engine's report, drained after
## window A so it describes that window. The residual "engine main loop + present +
## unattributed" is left for the reader: A - (render_cpu + setup_cpu + process_total
## + script), which is why every row is printed rather than a pre-computed total.
##
##   bash probes/run_probe.sh probes/probe_frame_slice.gd      (headless)
##   <godot> --path . --script res://probes/probe_frame_slice.gd  (windowed: real renderer)
##
## Run it windowed for the renderer rows; headless reports the dummy driver.

const SETTLE_FRAMES := 60
const WINDOW_FRAMES := 600
const AUTO_LOAD_FRAMES := 30

const AUTOLOADS := ["UIScale", "BlockIconRenderer", "LiquidAnimator", "ToolLoader",
	"MenuLayer", "Tooltips"]

var cm: Node
var player: Node
var disabled: Array[Node] = []

func _initialize() -> void:
	_run()

func _measure(frames: int) -> float:
	var start := Time.get_ticks_usec()
	for i in range(frames):
		await process_frame
	return float(Time.get_ticks_usec() - start) / 1000.0 / float(max(1, frames))

## Disables `_process`/`_physics_process`/`_input` on every GDScript node under
## `root`, remembering exactly which ones it touched so re-enabling cannot switch on
## a node the game had left off.
func _disable_scripts(node: Node) -> void:
	if node.get_script() is GDScript:
		if node.is_processing() or node.is_physics_processing():
			disabled.append(node)
			node.set_process(false)
			node.set_physics_process(false)
			node.set_process_input(false)
	for child in node.get_children():
		_disable_scripts(child)

func _restore_scripts() -> void:
	for node in disabled:
		if is_instance_valid(node):
			node.set_process(true)
			node.set_physics_process(true)
			node.set_process_input(true)
	disabled.clear()

func _set_autoloads(on: bool) -> void:
	for name in AUTOLOADS:
		var node := root.get_node_or_null(NodePath(name))
		if node == null:
			continue
		node.set_process(on)
		node.set_physics_process(on)

func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	var main: Node = scene.instantiate()
	root.add_child(main)
	cm = main.get_node_or_null("ChunkManager")
	player = main.get_node_or_null("Player")
	if cm == null or player == null:
		print("PROBE FAIL: ChunkManager / Player missing")
		quit(1)
		return
	var cam: Camera3D = player.get_node_or_null("Camera3D")
	if cam != null:
		cam.make_current()
	# The engine only measures a viewport's render time when asked; without this
	# the report's render and setup rows are zeros dressed as measurements.
	RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(), true)

	# Let settings load, the disc fill and the streaming quiet down: the windows
	# have to describe a settled frame, not the boot.
	var waited := 0
	while waited < 300:
		await process_frame
		waited += 1
		if player.is_on_floor() and waited > 30:
			break
	for i in range(SETTLE_FRAMES):
		await process_frame

	var report: PackedStringArray = cm.get_performance_report().split("\n")
	var a: float = await _measure(WINDOW_FRAMES)
	print("probe: SLICE_A ms=%.4f fps=%.1f frames=%d" % [a, 1000.0 / maxf(a, 0.0001), WINDOW_FRAMES])
	# Directly from the engine, after the window: the reported averages need
	# measurement history, so reading them any earlier reads zeros.
	var vp: RID = root.get_viewport_rid()
	# These already come back in milliseconds (0.042, not 42): do not scale them.
	print("probe: ENGINE setup_cpu_ms=%.4f render_cpu_ms=%.4f render_gpu_ms=%.4f" % [
		RenderingServer.get_frame_setup_time_cpu(),
		RenderingServer.viewport_get_measured_render_time_cpu(vp),
		RenderingServer.viewport_get_measured_render_time_gpu(vp)])
	for line in report:
		var l: String = line.strip_edges()
		if l.contains("delta_avg") or l.contains("ProcessTotal") or l.contains("render_") \
				or l.contains("setup") or l.contains("ChunkManagerProcess") or l.contains("draw_calls"):
			print("probe: PERF " + l)

	_disable_scripts(root)
	for i in range(AUTO_LOAD_FRAMES):
		await process_frame
	var b: float = await _measure(WINDOW_FRAMES)
	print("probe: SLICE_B_ms=%.4f (all GDScript process off)" % b)
	_restore_scripts()
	for i in range(AUTO_LOAD_FRAMES):
		await process_frame

	_set_autoloads(false)
	for i in range(AUTO_LOAD_FRAMES):
		await process_frame
	var c: float = await _measure(WINDOW_FRAMES)
	print("probe: SLICE_C_ms=%.4f (autoloads off)" % c)
	_set_autoloads(true)

	print("probe: DERIVED gdscript_all_ms=%.4f (A-B) autoloads_ms=%.4f (A-C) rest_of_scripts_ms=%.4f (C-B)" % [
		a - b, a - c, c - b])
	print("PROBE OK")
	quit(0)
