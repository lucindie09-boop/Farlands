extends SceneTree
## What the shader-effect stack costs a frame, as a number.
##
## The overlay's `_process` runs every frame in the HUD, whether any effect is on or
## not: it advances every history pair and walks every camera effect, then restores
## the camera. This builds the overlay alone in a SubViewport over a flat colour and
## times that frame body in a tight loop, twice -- with the stack off, and with a
## screen pass, its history pair and the camera effect all on -- so the cost probe
## covers both the idle walk and the cases that do work.
##
## The frame body is `step` on the native node (a native virtual is not callable by
## name). Run:
##
##   "$GODOT" --headless --path . --script res://probes/probe_shader_overlay_cost.gd
##
## Recorded in docs/rendering-notes.md: the script was 8.53 us min / 8.65 median
## off and 11.71 / 11.75 with CRT, Phosphor and Camera Jitter on; the native node is
## 1.52-1.53 / 1.53-1.56 off and 3.26-3.34 / 3.29-3.38 on across three runs.

const CALLS := 2000
const ROUNDS := 5


func _initialize() -> void:
	_run()


func _step(delta: float) -> void:
	_overlay.call("step", delta)


var _overlay: Control = null


func _measure(label: String) -> void:
	var samples: Array[float] = []
	for r in ROUNDS:
		var t0 := Time.get_ticks_usec()
		for i in CALLS:
			_step(1.0 / 60.0)
		samples.append(float(Time.get_ticks_usec() - t0) / float(CALLS))
	samples.sort()
	print("PROBE shader overlay %-12s min %6.2f us, median %6.2f us over %d calls x %d rounds"
		% [label, samples[0], samples[ROUNDS / 2], CALLS, ROUNDS])


func _run() -> void:
	var viewport := SubViewport.new()
	viewport.size = Vector2i(640, 480)
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	var host := Control.new()
	host.size = Vector2.ONE * 640.0
	viewport.add_child(host)
	var background := ColorRect.new()
	background.set_anchors_preset(Control.PRESET_FULL_RECT)
	background.color = Color(0.2, 0.4, 0.6)
	host.add_child(background)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 2)
	viewport.add_child(camera)
	camera.current = true

	_overlay = ClassDB.instantiate("ShaderOverlay") as Control
	host.add_child(_overlay)
	for i in 4:
		await process_frame

	_measure("off")
	_overlay.call("set_enabled", "crt", true)
	_overlay.call("set_enabled", "phosphor", true)
	_overlay.call("set_enabled", "camera_jitter", true)
	_measure("on")
	_overlay.call("set_enabled", "crt", false)
	_overlay.call("set_enabled", "phosphor", false)
	_overlay.call("set_enabled", "camera_jitter", false)
	print("PROBE PASS")
	quit(0)
