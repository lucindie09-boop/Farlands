extends SceneTree
## Headless frame-slice probe: what a frame in Main.tscn is actually made of.
##
## The table this fills used to be measured by hand. Every row here is either the
## engine's own monitor, the engine's own render timer, or our own phase timer:
##
##   wall_ms          one frame, frame to frame (Time.get_ticks_usec around the loop)
##   time_process_ms  Performance.TIME_PROCESS, the engine's own frame time
##   time_script_ms   Performance.TIME_SCRIPT, EVERY GDScript _process in the tree
##   process_total    our whole C++ frame, from the controller's phase timer
##   render_cpu/setup the engine's renderer CPU and frame setup, from the report
##
## The residual "engine main loop + present + unattributed" is computed by the
## reader as wall - (render_cpu + setup_cpu + process_total + script), which is
## why every source is printed rather than a pre-computed total: a table whose
## rows do not sum to the frame is a table with a hidden slice.
##
##   bash probes/run_probe.sh probes/probe_frame_slice.gd
##
## Headless: the renderer rows are the dummy driver's and say nothing about a
## real GPU. Run it in a window (drop --headless from the runner) for those.

const SETTLE_FRAMES := 90
const WINDOW_FRAMES := 240

var cm: Node
var player: Node

func _initialize() -> void:
	_run()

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

	# Let the settings load, the disc fill and the streaming quiet down: the
	# window has to describe a settled frame, not the boot.
	var waited := 0
	while waited < 300:
		await process_frame
		waited += 1
		if player.is_on_floor() and waited > 30:
			break
	for i in range(SETTLE_FRAMES):
		await process_frame

	# Drain the engine's per-interval timers so the report describes this window.
	cm.get_performance_report()

	var t_process := 0.0
	var t_script := 0.0
	var frames := 0
	var wall_start := Time.get_ticks_usec()
	for i in range(WINDOW_FRAMES):
		await process_frame
		t_process += Performance.get_monitor(Performance.TIME_PROCESS)
		t_script += Performance.get_monitor(Performance.TIME_SCRIPT)
		frames += 1
	var wall_ms := float(Time.get_ticks_usec() - wall_start) / 1000.0 / float(max(1, frames))
	var n := float(max(1, frames))

	print("probe: SLICE frames=%d fps=%.1f wall_ms=%.4f time_process_ms=%.4f time_script_ms=%.4f" % [
		frames, 1000.0 / maxf(wall_ms, 0.0001), wall_ms,
		t_process * 1000.0 / n, t_script * 1000.0 / n])

	for line in cm.get_performance_report().split("\n"):
		var l := line.strip_edges()
		if l.contains("window average") or l.contains("delta_avg") or l.contains("ProcessTotal") \
				or l.contains("render_") or l.contains("setup") or l.contains("ChunkManagerProcess") \
				or l.contains("draw_calls"):
			print("probe: PERF " + l)

	print("PROBE OK")
	quit(0)
