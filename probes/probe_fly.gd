extends SceneTree
## What a straight flight at 32 blocks per second costs the frame rate.
##
## The recorded baseline had the world standing still, which cannot be compared
## with V1: V1's measurement is a flight, and streaming is the part of a flight
## that costs frames. This probe waits until the same fill `probe_start_fill`
## measures has drained, then moves the player straight along +X for FLY_SECS,
## sampling the frame time every frame.
##
## The speed is per SECOND, not per frame. A per-frame step would let a faster
## machine cover more ground, meet more chunks and collect more hitches, and the
## two engines' counts would then describe two different flights instead of two
## different engines. `tools/vk/vk_scene.cpp` flies at the same constant
## (`kFlyBlocksPerSecond`, 32), and travels +X as well.
##
## The frame times are whole-frame: this probe makes no performance-report call
## inside the flight, because the report costs milliseconds and would be charged
## to the frame it lands in. The pending-mesh count is the one cheap call that
## says whether a hitch was the stream arriving.
##
##   RD=32 FLY_SECS=20 probes/probe_fly.gd
##
## One line a second, then one summary line:
##   PROBE fly summary blocks=640.0 seconds=20.00 bps=32.0 frames=... mean=...ms ...

const DEFAULT_RENDER_DISTANCE := 32
## The same constant V1 flies at (`kFlyBlocksPerSecond` in tools/vk/vk_scene.cpp).
const FLY_BPS := 32.0
## V1's flight altitude: `camera.y = 300` in tools/vk/vk_scene.cpp, i.e. about 48
## blocks above the surface band a spawn sits on. The probe re-teleports to this
## height every frame -- that is also what keeps a flying CharacterBody3D up,
## since gravity never gets a frame in which to pull it down.
const DEFAULT_FLY_Y := 300.0
const DEFAULT_FLY_SECS := 20.0
## rd=32 has to load a fresh world before the flight can start, and on this
## desktop that load alone runs past two minutes.
const DEFAULT_READY_SECS := 300.0

var main: Node
var cm: Node
## Untyped on purpose: the probe calls the game's own `teleport_to`, which is not
## part of `Node`, and the game's player script owns what it means.
var player

func _initialize() -> void:
	_run()

func _env_int(name: String, fallback: int) -> int:
	var raw := OS.get_environment(name)
	return int(raw) if raw.is_valid_int() else fallback

func _env_float(name: String, fallback: float) -> float:
	var raw := OS.get_environment(name)
	return float(raw) if raw.is_valid_float() else fallback

## "Loaded chunks: 20236" -> 20236
func _value(report: String, label: String) -> int:
	for line in report.split("\n"):
		if line.contains(label):
			return int(line.get_slice(":", 1).strip_edges().split(" ")[0])
	return -1

## The window the run actually got, so a resolution mismatch shows up in the
## output instead of being assumed away by whoever compares the two engines.
func _window_text() -> String:
	var size := DisplayServer.window_get_size()
	return "%dx%d" % [size.x, size.y]

## The same three conditions `probe_fps_settle.gd` counts as drained: the fill's
## own predicate, no mesh work in flight, no dirty chunk queued. Flying before
## that would measure the load, not the flight.
func _drained() -> bool:
	return bool(cm.call("is_fill_settled")) \
		and not bool(cm.call("has_pending_mesh_work")) \
		and int(cm.call("get_pending_chunk_mesh_count")) == 0

func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE fly FAILED main.tscn missing")
		quit(0)
		return
	main = scene.instantiate()
	root.add_child(main)
	# The real Continue press, exactly as probe_fps_settle now does it. `_booted` and
	# `_release` were never MenuLayer members, so this block used to hide the title and
	# leave the menu processing over the world: the flight's frame times carried the
	# menu's cost (0.83 ms of a still frame in the real world against 3.2 ms through the
	# old boot). Press the title's own handler and wait for the transition.
	current_scene = main
	await process_frame
	await process_frame
	var menu := root.get_node_or_null("MenuLayer")
	if menu != null:
		if menu.has_method("_on_start"):
			menu.call("_on_start")
		var deadline := Time.get_ticks_msec() + 30000
		while Time.get_ticks_msec() < deadline:
			var title := menu.get("_title") as CanvasItem
			if (title == null or not title.visible) and not bool(menu.get("_busy")):
				break
			await process_frame

	cm = main.get_node_or_null("ChunkManager")
	player = main.get_node_or_null("Player")
	if cm == null or player == null:
		print("PROBE fly FAILED ChunkManager / Player missing from main.tscn")
		quit(0)
		return

	var rd := _env_int("RD", DEFAULT_RENDER_DISTANCE)
	var fly_y := _env_float("PROBE_FLY_Y", DEFAULT_FLY_Y)
	var fly_secs := maxf(0.5, _env_float("FLY_SECS", DEFAULT_FLY_SECS))
	var ready_secs := maxf(10.0, _env_float("PROBE_READY_SECS", DEFAULT_READY_SECS))
	cm.set("render_distance", rd)
	# The far field, when a comparison needs it held constant across engines: the same
	# property the game's menu sets, and off unless the run asks for it.
	if OS.get_environment("FARLANDS_PROBE_FAR") == "1":
		cm.set("lod_grid_enabled", true)
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	Engine.max_fps = 0
	# V1 holds yaw 0 while it travels +X, i.e. it looks down -Z; printing the
	# game's forward axis says whether the two frusta are looking the same way,
	# which they are only if the player happened to spawn facing -Z.
	var forward := Vector3.ZERO
	var cam := root.get_camera_3d()
	if cam != null:
		forward = -cam.global_transform.basis.z
	print("PROBE fly start rd=%d window=%s bps=%.1f y=%.0f secs=%.1f forward=(%.2f,%.2f,%.2f)" % [
		rd, _window_text(), FLY_BPS, fly_y, fly_secs, forward.x, forward.y, forward.z])

	var ready_start := Time.get_ticks_usec()
	while not _drained():
		var waited := float(Time.get_ticks_usec() - ready_start) / 1_000_000.0
		if waited >= ready_secs:
			print("PROBE fly FAILED the stream did not drain within %.0f s (settled=%d pending_mesh=%d queue=%d)" % [
				ready_secs, 1 if bool(cm.call("is_fill_settled")) else 0,
				1 if bool(cm.call("has_pending_mesh_work")) else 0,
				int(cm.call("get_pending_chunk_mesh_count"))])
			quit(0)
			return
		await process_frame
	print("PROBE fly ready after %.1fs" % (float(Time.get_ticks_usec() - ready_start) / 1_000_000.0))

	# Straight along +X from the player's spawn column, at V1's altitude: this is a
	# streaming and frame-time load, not a terrain-following test, and the same
	# start column and height as V1's (0, 300, 0) means both engines cross the same
	# terrain line for the same seed.
	var start_pos: Vector3 = player.global_position
	var start_us := Time.get_ticks_usec()
	var frames := 0
	var ms_sum := 0.0
	var worst := 0.0
	var over16 := 0
	var over33 := 0
	var window: Array[float] = []
	var next_second := 1
	while true:
		var t := float(Time.get_ticks_usec() - start_us) / 1_000_000.0
		if t >= fly_secs:
			break
		# Distance is a function of elapsed time, so two machines fly the same
		# line in the same wall time whatever their frame rate is.
		player.call("teleport_to", Vector3(start_pos.x + FLY_BPS * t, fly_y, start_pos.z))
		var frame_start := Time.get_ticks_usec()
		await process_frame
		var ms := float(Time.get_ticks_usec() - frame_start) / 1000.0
		frames += 1
		ms_sum += ms
		worst = maxf(worst, ms)
		window.append(ms)
		if ms > 16.7:
			over16 += 1
		if ms > 33.4:
			over33 += 1
		var now := float(Time.get_ticks_usec() - start_us) / 1_000_000.0
		if now >= float(next_second):
			var total := 0.0
			var second_worst := 0.0
			for value in window:
				total += float(value)
				second_worst = maxf(second_worst, float(value))
			print("PROBE fly t=%d frames=%d mean=%.2fms worst=%.2fms x=%.1f pending_mesh=%d queue=%d" % [
				next_second, window.size(), total / float(max(1, window.size())),
				second_worst, start_pos.x + FLY_BPS * now,
				1 if bool(cm.call("has_pending_mesh_work")) else 0,
				int(cm.call("get_pending_chunk_mesh_count"))])
			window.clear()
			next_second += 1

	var seconds := float(Time.get_ticks_usec() - start_us) / 1_000_000.0
	var mean := ms_sum / float(max(1, frames))
	# Read once, after the flight: the report costs milliseconds and would be
	# charged to whatever frame it landed in.
	var loaded := _value(cm.get_performance_report(), "Loaded chunks:")
	# `bps` is the flown speed, `fps` the frame rate: the two were the same field
	# once, which is the sort of thing that gets quoted as the flight speed.
	print("PROBE fly summary blocks=%.1f seconds=%.2f bps=%.1f fps=%.1f frames=%d mean=%.2fms worst=%.2fms over16=%d over33=%d loaded=%d forward=(%.2f,%.2f,%.2f)" % [
		FLY_BPS * seconds, seconds, FLY_BPS, float(frames) / maxf(0.001, seconds), frames,
		mean, worst, over16, over33, loaded, forward.x, forward.y, forward.z])
	print("PROBE fly OK")
	quit(0)
