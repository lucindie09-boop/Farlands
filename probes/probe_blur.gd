extends SceneTree
## Screen Blur's dual-Kawase chain, as nodes and pixels.
##
## WINDOWED: the second half reads the rendered frame back, and the dummy renderer
## of --headless has no frame to read. The overlay is the scene's scripted class
## (`scripts/shader_overlay_keys.gd`), not the native one, because the chain is
## built by the script the scene attaches; the registry and the native passes it
## hangs off are still the real registry.
##
## What it pins:
##   - the registry's blur pass is still one entry with one rect and one copy,
##     and the five passes in front of it exist only while the effect is on
##   - the draw order is the chain's: three downsamples, two upsamples, then the
##     registry's pass, each with its copy before it
##   - every pass's pyramid level and every material's strength and offset are
##     the registry's values, and changing a row reaches all six
##   - a hard edge is softened in the rendered frame, far pixels keep their
##     colour, and strength 0 is exactly the frame that was there before
##
##   "$GODOT" --path . --script res://probes/probe_blur.gd

const WIDTH := 480
const HEIGHT := 270
const HALF := WIDTH / 2
const BLUR_ID := "blur"
const CHAIN := ["blurDown1", "blurDown2", "blurDown3", "blurUp1", "blurUp2", "blur"]

var _failures := 0
var _viewport: SubViewport = null
var _overlay: Control = null


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-66s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _step_wait(frames: int) -> void:
	for i in frames:
		await process_frame


func _capture() -> Image:
	await RenderingServer.frame_post_draw
	return _viewport.get_texture().get_image()


func _lum(img: Image, x: int, y: int) -> float:
	var c := img.get_pixel(x, y)
	return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b


func _mean(img: Image) -> float:
	var total := 0.0
	var count := 0
	for y in range(0, img.get_height(), 4):
		for x in range(0, img.get_width(), 4):
			total += _lum(img, x, y)
			count += 1
	return total / maxf(float(count), 1.0)


func _run() -> void:
	_viewport = SubViewport.new()
	_viewport.size = Vector2i(WIDTH, HEIGHT)
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(_viewport)

	# A hard vertical edge down the middle of the frame: the blur's whole job is
	# to move those two colours into each other without moving the fields.
	var card := Image.create(2, 1, false, Image.FORMAT_RGBA8)
	card.set_pixel(0, 0, Color(0.1, 0.1, 0.1))
	card.set_pixel(1, 0, Color(0.9, 0.9, 0.9))
	var ground := TextureRect.new()
	ground.size = Vector2(WIDTH, HEIGHT)
	ground.texture = ImageTexture.create_from_image(card)
	ground.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	ground.stretch_mode = TextureRect.STRETCH_SCALE
	ground.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	_viewport.add_child(ground)

	var script := load("res://scripts/shader_overlay_keys.gd")
	if script == null:
		print("PROBE FAIL: no scripts/shader_overlay_keys.gd")
		_finish(1)
		return
	_overlay = script.new() as Control
	if _overlay == null:
		print("PROBE FAIL: the script does not build a Control")
		_finish(1)
		return
	_viewport.add_child(_overlay)
	await _step_wait(6)

	# The registry's pass and the five the script adds, in draw order.
	var order: Array = []
	for child in _overlay.get_children():
		if child is ColorRect and String(child.name) in CHAIN:
			order.append(String(child.name))
	_ok("chain: the five scripted passes and the registry's, in draw order",
		order == CHAIN, str(order))

	var copies_ok := true
	var off_ok := true
	for pass_name in CHAIN:
		var copy := _overlay.get_node_or_null(String(pass_name) + "BackBuffer") as BackBufferCopy
		var rect := _overlay.get_node_or_null(pass_name) as ColorRect
		if copy == null or rect == null or copy.get_index() + 1 != rect.get_index():
			copies_ok = false
		if rect == null or rect.visible:
			off_ok = false
		if copy == null or copy.visible \
				or copy.copy_mode != BackBufferCopy.COPY_MODE_DISABLED:
			off_ok = false
	_ok("chain: every pass has its copy immediately before it", copies_ok)
	_ok("chain: the chain is off with its effect", off_ok)

	var native := _overlay.get_node_or_null(BLUR_ID) as ColorRect
	var materials_ok := native != null
	var scales: Array = []
	for pass_name in CHAIN:
		var rect := _overlay.get_node_or_null(pass_name) as ColorRect
		var material := rect.material as ShaderMaterial if rect != null else null
		if material == null or material.shader == null:
			materials_ok = false
			continue
		scales.append(float(material.get_shader_parameter("blur_scale")))
		var want := "res://assets/shaders/blur_downsample.gdshader" \
			if String(pass_name).begins_with("blurDown") \
			else "res://assets/shaders/blur.gdshader"
		if material.shader.resource_path != want:
			materials_ok = false
		if not is_equal_approx(float(material.get_shader_parameter("blur_amount")), 0.2):
			materials_ok = false
		if not is_equal_approx(float(material.get_shader_parameter("blur_radius")), 1.8):
			materials_ok = false
	# Down 1, 2, 4; up 4, 2; the registry's final pass 1.
	var levels_ok := scales == [1.0, 2.0, 4.0, 4.0, 2.0, 1.0]
	_ok("chain: downsample, downsample, downsample, upsample, upsample, registry",
		levels_ok, str(scales))
	_ok("materials: each pass draws its half's shader with the registry's values",
		materials_ok)

	# The frame before the effect: a hard edge, and the two fields that must stay.
	var off := await _capture()
	var off_mean := _mean(off)
	# Two pixels inside each field and eight away: the first pair is where the
	# kernels reach across the edge, the second is where they must leave it alone.
	var dark := _lum(off, HALF - 2, HEIGHT / 2)
	var light := _lum(off, HALF + 2, HEIGHT / 2)
	var field_dark := _lum(off, HALF - 8, HEIGHT / 2)
	var field_light := _lum(off, HALF + 8, HEIGHT / 2)

	_overlay.call("set_enabled", BLUR_ID, true)
	await _step_wait(4)
	var on_ok := true
	for pass_name in CHAIN:
		var copy := _overlay.get_node_or_null(String(pass_name) + "BackBuffer") as BackBufferCopy
		var rect := _overlay.get_node_or_null(pass_name) as ColorRect
		if rect == null or not rect.visible:
			on_ok = false
		if copy == null or not copy.visible \
				or copy.copy_mode != BackBufferCopy.COPY_MODE_VIEWPORT:
			on_ok = false
	_ok("enable: every pass shows its rect and copy", on_ok and bool(_overlay.call("is_enabled", BLUR_ID)))

	var on := await _capture()
	var on_mean := _mean(on)
	var near_dark := _lum(on, HALF - 2, HEIGHT / 2)
	var near_light := _lum(on, HALF + 2, HEIGHT / 2)
	var far := absf(_lum(on, 20, HEIGHT / 2) - _lum(off, 20, HEIGHT / 2))
	_ok("pixels: the edge softens toward the other field",
		near_dark > dark + 0.005 and near_light < light - 0.005,
		"dark %.3f -> %.3f, light %.3f -> %.3f" % [dark, near_dark, light, near_light])
	_ok("pixels: the fields away from the edge keep their colour", far < 0.01,
		"%.4f" % far)
	_ok("pixels: the fields just inside the edge keep their own colour",
		absf(_lum(on, HALF - 8, HEIGHT / 2) - field_dark) < 0.02 \
			and absf(_lum(on, HALF + 8, HEIGHT / 2) - field_light) < 0.02,
		"%.3f / %.3f" % [_lum(on, HALF - 8, HEIGHT / 2), _lum(on, HALF + 8, HEIGHT / 2)])
	_ok("pixels: the blur keeps the frame's average", absf(on_mean - off_mean) < 0.01,
		"%.4f -> %.4f" % [off_mean, on_mean])

	# At full strength the reach is five times the default, so the chain has to
	# be plainly visible: the two sides of the edge end up well inside the fields
	# they started in. This is the check that the kernels are drawing at all; the
	# reach check below cannot tell a chain that does nothing from one whose
	# offset is zero.
	_overlay.call("set_value", BLUR_ID, "blur_amount", 1.0)
	await _step_wait(3)
	var full := await _capture()
	var full_dark := _lum(full, HALF - 2, HEIGHT / 2)
	var full_light := _lum(full, HALF + 2, HEIGHT / 2)
	_ok("strength 1: the chain's kernels blur the edge",
		full_dark > 0.3 and full_light < 0.7,
		"dark %.3f -> %.3f, light %.3f -> %.3f" % [dark, full_dark, light, full_light])

	# The reach is the chain's own uniform: at 0 every tap lands on its own texel,
	# so six passes are the frame that was there before - which is also the check
	# that a row reaches all six materials, not just the registry's.
	_overlay.call("set_value", BLUR_ID, "blur_amount", 0.0)
	await _step_wait(3)
	var zero := await _capture()
	var zero_diff := 0.0
	for x in range(0, WIDTH, 8):
		zero_diff = maxf(zero_diff, absf(_lum(zero, x, HEIGHT / 2) - _lum(off, x, HEIGHT / 2)))
	_ok("strength 0: six passes write the frame back unchanged", zero_diff < 0.01,
		"max %.4f" % zero_diff)
	_overlay.call("set_value", BLUR_ID, "blur_amount", 0.2)

	# Off again: the chain stops drawing and the hard edge is back.
	_overlay.call("set_enabled", BLUR_ID, false)
	await _step_wait(4)
	var back := await _capture()
	var back_diff := 0.0
	for x in range(0, WIDTH, 8):
		back_diff = maxf(back_diff, absf(_lum(back, x, HEIGHT / 2) - _lum(off, x, HEIGHT / 2)))
	_ok("off: the chain hides and the hard edge is back", back_diff < 0.01,
		"max %.4f" % back_diff)
	_ok("state: the blur is off again", not bool(_overlay.call("is_enabled", BLUR_ID)))
	_finish(0)


func _finish(code: int) -> void:
	print("PROBE blur: %d failure(s)" % _failures)
	quit(1 if _failures else code)
