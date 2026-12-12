extends SceneTree
## The frame the game gives the player: boot the real Boot.tscn, press Continue the way
## the title does, and sample the frame intervals once the world is up.
##
## The settle and fill probes release the title by hand (`menu._release()`), which skips
## the boot's own transition. This one takes the real path, so its number is the frame a
## player stands in, and it is sampled twice: as the game is configured (its own vsync and
## fps cap) and again with both off, because a capped frame measures the cap.
##
##   probes/run_probe_shot.sh probes/probe_played_fps.gd 240

const SECS := 8.0
const BOOT_TIMEOUT_MS := 30000

var menu: Node
var cm: Node
var player: Node
var ok := true

func _initialize() -> void:
	_run()

func _fail(message: String) -> void:
	ok = false
	print("PROBE played FAIL: " + message)

# The title is a CanvasItem the layer exposes as `_title`; `_busy` is true while a
# transition runs, so "the world took over" is the title hidden and the layer idle.
func _title_visible() -> bool:
	var t = menu.get("_title")
	return t is CanvasItem and (t as CanvasItem).visible

func _title_gone() -> bool:
	var t = menu.get("_title")
	var hidden: bool = not (t is CanvasItem) or not (t as CanvasItem).visible
	return hidden and not bool(menu.get("_busy"))

func _wait_until(condition: Callable, budget_ms: int) -> bool:
	var deadline := Time.get_ticks_msec() + budget_ms
	while not bool(condition.call()):
		if Time.get_ticks_msec() > deadline:
			return false
		await process_frame
	return true

# One sample: frames, mean and worst of SECS, plus what the frame drew underpins the number.
func _sample(tag: String) -> void:
	var frames := 0
	var total := 0.0
	var worst := 0.0
	var begin := Time.get_ticks_usec()
	var next_report := begin + 1_000_000
	while Time.get_ticks_usec() - begin < int(SECS * 1_000_000.0):
		var start := Time.get_ticks_usec()
		await process_frame
		var ms := float(Time.get_ticks_usec() - start) / 1000.0
		frames += 1
		total += ms
		worst = maxf(worst, ms)
		if Time.get_ticks_usec() >= next_report:
			next_report += 1_000_000
			print("PROBE played %s t=%d frames=%d mean=%.2fms worst=%.2fms engine_fps=%d draws=%d prims=%d" % [
				tag, int((Time.get_ticks_usec() - begin) / 1_000_000.0), frames, total / float(frames), worst,
				Engine.get_frames_per_second(),
				int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)),
				int(Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME))])
	print("PROBE played %s summary secs=%.1f frames=%d mean=%.2fms worst=%.2fms" % [
		tag, SECS, frames, total / float(frames), worst])

func _run() -> void:
	var packed := load("res://Boot.tscn") as PackedScene
	if packed == null:
		_fail("Boot.tscn did not load")
		quit(1)
		return
	var boot := packed.instantiate()
	root.add_child(boot)
	current_scene = boot
	menu = root.get_node_or_null("MenuLayer")
	if menu == null:
		_fail("MenuLayer is missing")
		quit(1)
		return
	if not await _wait_until(_title_visible, BOOT_TIMEOUT_MS):
		_fail("the title never opened")
		quit(1)
		return
	# The real press: the title's own handler, held until the world is up behind it.
	menu._on_start()
	if not await _wait_until(_title_gone, BOOT_TIMEOUT_MS):
		_fail("the Continue transition never finished")
		quit(1)
		return
	cm = get_root().find_child("ChunkManager", true, false)
	player = get_root().find_child("Player", true, false)
	print("PROBE played booted: window=%dx%d vsync=%d max_fps=%d rd=%d far=%s" % [
		DisplayServer.window_get_size().x, DisplayServer.window_get_size().y,
		DisplayServer.window_get_vsync_mode(), Engine.max_fps,
		int(cm.get("render_distance")) if cm != null else -1,
		str(cm.get("lod_grid_enabled")) if cm != null else "?"])
	# As configured: the game's own cap and vsync.
	await _sample("as_played")
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	Engine.max_fps = 0
	await _sample("uncapped")
	print("PROBE played %s" % ("OK" if ok else "FAILED"))
	quit(0 if ok else 1)
