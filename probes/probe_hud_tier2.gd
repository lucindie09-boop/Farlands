extends SceneTree
## The five always-on HUD nodes, native.
##
## Four scripts became native nodes in this tier (scripts/fps_counter.gd,
## scripts/godrays_overlay.gd, scripts/hurt_overlay.gd,
## scripts/block_break_overlay.gd), and the fifth (scripts/shader_overlay_keys.gd)
## moved onto the native ShaderOverlay it was already bolted onto. This pins the
## things a script had and a native node can lose without an error: the property the
## settings menu writes, the signal the player fires, the uniform the shader reads,
## and the key the overlay answers.
##
## WINDOWED: Input.mouse_mode and the font override need a real window, and
## --headless refuses the input singleton's mouse modes.
##
##   "res://probes/run_probe_shot.sh" probes/probe_hud_tier2.gd 240

# Only the names: a literal path to a file that is meant to be gone is a hole the
# res:// check is right to refuse, and joining here keeps the probe honest instead.
const GONE := [
	"fps_counter",
	"godrays_overlay",
	"hurt_overlay",
	"block_break_overlay",
	"shader_overlay_keys",
]

var _failures := 0


# The player as the overlays see it: a `health` property and a `damaged` signal, the
# two things the scripts read. The real PlayerController is native and cannot be
# built here without a world.
class FakePlayer extends Node:
	signal damaged(amount: int)
	var health := 20


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-66s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _step_wait(frames: int) -> void:
	for i in frames:
		await process_frame


func _near(a: float, b: float, eps := 1e-5) -> bool:
	return absf(a - b) <= eps


func _finish(code: int) -> void:
	print("PROBE DONE %d" % code if _failures == 0 else "PROBE FAILED %d" % _failures)
	quit(code)


func _shader_path(node: CanvasItem) -> String:
	var mat := node.get_material() as ShaderMaterial
	if mat == null or mat.shader == null:
		return ""
	return mat.shader.resource_path


func _run() -> void:
	# One frame before anything is built: a node added from `_initialize` enters the
	# tree only once the SceneTree is running, and these checks read what `_ready` set
	# up (the material, the font, the chain).
	await _step_wait(1)
	for node_class in ["FpsCounter", "GodRaysOverlay", "HurtOverlay", "BlockBreakOverlay"]:
		_ok("class: %s is registered" % node_class, ClassDB.class_exists(node_class))
	for script_name in GONE:
		var path := "res://scripts/%s.gd" % script_name
		_ok("gone: %s is not on disk" % script_name, not ResourceLoader.exists(path))

	# A Main/Player for the two HUD overlays to resolve, as the scene has.
	var main := Node.new()
	main.name = "Main"
	root.add_child(main)
	var player := FakePlayer.new()
	player.name = "Player"
	main.add_child(player)

	_check_fps()
	_check_godrays()
	_check_hurt(main, player)
	_check_break()
	await _check_keys()

	_finish(0 if _failures == 0 else 1)


func _check_fps() -> void:
	var fps := FpsCounter.new()
	root.add_child(fps)
	# The real `_process` would count frames between our steps; every node here is
	# driven by hand so the numbers are the rules and not the probe's frame rate.
	fps.set_process(false)

	_ok("fps: is a Label", fps is Label)
	# 15 units at the autoload's default scale of 2 is the 30 px the scene used to pin,
	# so the readout grows with the rest of the HUD instead of staying a 30 px label.
	_ok("fps: the label is 15 GUI units at the autoload's scale",
		fps.get_theme_font_size("font_size") == 30, str(fps.get_theme_font_size("font_size")))
	_ok("fps: the menu's update_interval round-trips", _near(fps.update_interval, 0.25))

	# Two frames over 0.3 s: 2 / 0.3 rounds to 7. The first step is inside the window,
	# so the label must still be empty then.
	fps.step(0.2)
	_ok("fps: nothing is painted before the interval ends", fps.text == "", fps.text)
	fps.step(0.1)
	_ok("fps: the count is frames over the interval", fps.text == "FPS: 7", fps.text)
	_ok("fps: the window resets after a reading", fps.get_frames() == 0 and _near(fps.get_timer(), 0.0))

	# A zero interval is floored, so a hand-edited settings file cannot repaint every
	# frame; the reading is still of the frames it actually saw.
	fps.update_interval = 0.0
	fps.step(0.05)
	_ok("fps: an interval of 0 still reads the frames it saw", fps.text == "FPS: 20", fps.text)
	fps.free()


func _check_godrays() -> void:
	var rays := GodRaysOverlay.new()
	root.add_child(rays)
	rays.set_process(false)
	_ok("godrays: is a ColorRect", rays is ColorRect)
	_ok("godrays: draws the godrays shader",
		_shader_path(rays) == "res://assets/shaders/godrays.gdshader", _shader_path(rays))
	rays.quality = 150
	_ok("godrays: the menu's quality round-trips", rays.quality == 150, str(rays.quality))
	rays.samples_override = 7
	_ok("godrays: the probe's override round-trips", rays.samples_override == 7)
	# No world in this probe, so the frame body returns before it touches the shader:
	# what it must not do is fall over, and the tap count must stay unset.
	rays.step(0.016)
	_ok("godrays: no world means no taps written", rays.get_samples() == 0, str(rays.get_samples()))
	rays.free()


func _check_hurt(parent: Node, player: FakePlayer) -> void:
	var hurt := HurtOverlay.new()
	parent.add_child(hurt)
	hurt.set_process(false)
	_ok("hurt: is a ColorRect", hurt is ColorRect)
	_ok("hurt: draws the hurt vignette",
		_shader_path(hurt) == "res://assets/shaders/hurt_vignette.gdshader", _shader_path(hurt))

	# Full health: nothing flashes and nothing beats.
	player.health = 20
	hurt.step(0.1)
	_ok("hurt: full health is a still screen", _near(hurt.get_flash(), 0.0) and _near(hurt.get_pulse(), 0.0))

	# A hit of 3 (one and a half hearts of 6): half the flash, then a third of it gone
	# after 0.1 s of the 0.32 s fade.
	player.damaged.emit(3)
	_ok("hurt: a 3-damage hit flashes half", _near(hurt.get_flash(), 0.5), str(hurt.get_flash()))
	hurt.step(0.1)
	_ok("hurt: the flash fades over 0.32 s", _near(hurt.get_flash(), 0.5 - 0.1 / 0.32),
		str(hurt.get_flash()))
	var mat := hurt.get_material() as ShaderMaterial
	_ok("hurt: the shader is given the flash",
		mat != null and _near(float(mat.get_shader_parameter("flash")), hurt.get_flash()))

	# Under four half-hearts the beat runs, and only then.
	player.health = 2
	hurt.step(0.05)
	var pulse: float = hurt.get_pulse()
	_ok("hurt: low health beats", pulse > 0.0 and pulse < 0.55, str(pulse))
	_ok("hurt: the shader is given the pulse",
		mat != null and _near(float(mat.get_shader_parameter("pulse")), pulse))
	player.health = 0
	hurt.step(0.05)
	_ok("hurt: at zero health the beat is released, not restarted", hurt.get_pulse() <= pulse)
	hurt.free()


func _check_break() -> void:
	var overlay := BlockBreakOverlay.new()
	root.add_child(overlay)
	overlay.set_process(false)
	_ok("break: is a Node3D", overlay is Node3D)
	# No world and no player: the frame body has to no-op, not build parts for a block
	# that is not there.
	overlay.step(0.016)
	_ok("break: nothing mined means no parts", overlay.get_part_count() == 0,
		str(overlay.get_part_count()))
	overlay.free()


func _check_keys() -> void:
	var overlay := ShaderOverlay.new()
	root.add_child(overlay)
	overlay.set_process(false)
	# The chain is installed deferred, from `_ready`.
	await _step_wait(4)
	_ok("keys: the blur chain is installed on the overlay",
		overlay.get_node_or_null("BlurChain") != null)

	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
	var start: bool = overlay.is_enabled("blur")
	_ok("keys: a pressed N is the overlay's", overlay.handle_input(_key(KEY_N, true)))
	_ok("keys: N toggles the blur pass", overlay.is_enabled("blur") != start)
	_ok("keys: a pressed M is not", not overlay.handle_input(_key(KEY_M, true)))
	_ok("keys: an N release is not", not overlay.handle_input(_key(KEY_N, false)))
	var echo := _key(KEY_N, true)
	echo.echo = true
	_ok("keys: an echoed N is not", not overlay.handle_input(echo))
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	var before: bool = overlay.is_enabled("blur")
	_ok("keys: with the mouse released the keyboard is not the game's",
		not overlay.handle_input(_key(KEY_N, true)) and overlay.is_enabled("blur") == before)
	# The printed key is the fallback for layouts that do not report a physical one.
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
	var printed := InputEventKey.new()
	printed.keycode = KEY_N
	printed.pressed = true
	_ok("keys: the printed key is the fallback", overlay.handle_input(printed))
	overlay.free()
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE


func _key(code: Key, pressed: bool) -> InputEventKey:
	var event := InputEventKey.new()
	event.physical_keycode = code
	event.pressed = pressed
	return event
