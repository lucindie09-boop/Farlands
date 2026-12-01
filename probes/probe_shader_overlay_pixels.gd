extends SceneTree
## One screen pass over a fixed frame, as pixels: the overlay's whole drawing path in
## a SubViewport of its own -- ground, rect, copy, shader -- with nothing of the world
## in it, so two runs can be compared byte for byte.
##
## `probe_shaders_shot.gd` checks the live menu and the live world; this one is the
## still: a 2x2 colour card stretched over 320x180, the `invert` pass (no TIME, no
## history) switched on, and the frame read back and hashed. It prints the off and on
## hashes and the corner pixels, and holds the on frame to the shader's own arithmetic
## -- every channel is one minus what it was -- so a pass that draws the wrong layer,
## the wrong rect or nothing at all cannot pass.
##
## WINDOWED: the dummy renderer of --headless has no frame to read.
##
##   "$GODOT" --path . --script res://probes/probe_shader_overlay_pixels.gd

const WIDTH := 320
const HEIGHT := 180
const PASS_ID := "invert"


func _initialize() -> void:
	_run()


func _run() -> void:
	var viewport := SubViewport.new()
	viewport.size = Vector2i(WIDTH, HEIGHT)
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)

	var card := Image.create(2, 2, false, Image.FORMAT_RGBA8)
	card.set_pixel(0, 0, Color(0.9, 0.1, 0.1))
	card.set_pixel(1, 0, Color(0.1, 0.8, 0.2))
	card.set_pixel(0, 1, Color(0.2, 0.3, 0.9))
	card.set_pixel(1, 1, Color(0.85, 0.8, 0.15))
	var ground := TextureRect.new()
	ground.size = Vector2(WIDTH, HEIGHT)
	ground.texture = ImageTexture.create_from_image(card)
	ground.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	ground.stretch_mode = TextureRect.STRETCH_SCALE
	ground.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	viewport.add_child(ground)

	var overlay := ClassDB.instantiate("ShaderOverlay") as Control
	viewport.add_child(overlay)
	for i in 4:
		await process_frame

	await RenderingServer.frame_post_draw
	var off := viewport.get_texture().get_image()
	var off_hash := hash(off.get_data())

	overlay.call("set_enabled", PASS_ID, true)
	for i in 2:
		await process_frame
	await RenderingServer.frame_post_draw
	var on := viewport.get_texture().get_image()
	var on_hash := hash(on.get_data())

	var points := [Vector2i(8, 8), Vector2i(WIDTH - 8, 8), Vector2i(8, HEIGHT - 8),
		Vector2i(WIDTH / 2, HEIGHT / 2)]
	var expected := true
	var differs := false
	var samples := PackedStringArray()
	for point in points:
		var before := off.get_pixelv(point)
		var after := on.get_pixelv(point)
		samples.append("%s: %s -> %s" % [point, before, after])
		if absf(after.r - (1.0 - before.r)) > 0.02 \
				or absf(after.g - (1.0 - before.g)) > 0.02 \
				or absf(after.b - (1.0 - before.b)) > 0.02:
			expected = false
		if after != before:
			differs = true
	print("PROBE pixel: off %d, on %d, inverted %s, changed %s"
		% [off_hash, on_hash, expected, differs])
	for line in samples:
		print("PROBE pixel %s" % line)
	var ok := off_hash != on_hash and differs and expected
	print("PROBE %s" % ("PASS" if ok else "FAIL"))
	quit(0 if ok else 1)
