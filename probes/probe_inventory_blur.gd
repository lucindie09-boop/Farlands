extends SceneTree
## The inventory's screen blur: opening the screen turns the registry's `blur`
## entry on at the screen's own strength and offset, closing it puts back what
## the overlay had.
##
## Builds the real `Main.tscn`, so the inventory, the player and the overlay are
## the ones the game uses. Headless is enough: every check below reads the
## overlay's state and the draw order, not a rendered frame.
##
##   "$GODOT" --headless --path . --script res://probes/probe_inventory_blur.gd

const BLUR_ID := "blur"
const WANT_STRENGTH := 0.6
const WANT_OFFSET := 1.4
const BLUR_NODES := ["blurDown1", "blurDown2", "blurDown3", "blurUp1", "blurUp2", "blur"]
const SETTINGS_PATH := "user://settings.cfg"

var _failures := 0
# The world's own Screen Blur before this probe touched it: put back at the end, because
# the settings menu saves on exit and that save is the player's file.
var _start_on := false
var _start_amount := 0.0
var _start_radius := 0.0
var _overlay: ShaderOverlay = null
var _inventory: Control = null
var _dim: ColorRect = null
var _vignette: ColorRect = null
var _shadow: ColorRect = null
var _preview: SubViewport = null
var _hotbar: Control = null


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-64s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _amount() -> float:
	return float(_overlay.get_value(BLUR_ID, "blur_amount"))


func _radius() -> float:
	return float(_overlay.get_value(BLUR_ID, "blur_radius"))


## The highest layer any of the six blur passes (or their copies) is drawn at.
## The screen is above the chain when this is below the inventory's own layer.
func _blur_z() -> int:
	var z := -999
	for id in BLUR_NODES:
		var rect := _overlay.get_node_or_null(String(id)) as ColorRect
		var copy := _overlay.get_node_or_null(String(id) + "BackBuffer") as BackBufferCopy
		if rect == null or copy == null:
			return 999
		z = maxi(z, rect.z_index)
		z = maxi(z, copy.z_index)
	return z


func _run() -> void:
	var scene := load("res://Main.tscn") as PackedScene
	if scene == null:
		print("PROBE FAIL: no Main.tscn")
		_finish(1)
		return
	var main := scene.instantiate()
	root.add_child(main)
	for i in 12:
		await process_frame
	_overlay = main.get_node_or_null("HUD/ShaderOverlay") as ShaderOverlay
	_inventory = main.get_node_or_null("HUD/Inventory") as Control
	_dim = main.get_node_or_null("HUD/InventoryDim") as ColorRect
	_vignette = main.get_node_or_null("HUD/InventoryVignette") as ColorRect
	_shadow = main.get_node_or_null("HUD/InventoryShadow") as ColorRect
	_hotbar = main.get_node_or_null("HUD/Hotbar") as Control
	if _overlay == null or _inventory == null:
		print("PROBE FAIL: no HUD/ShaderOverlay or HUD/Inventory")
		_finish(1)
		return
	var chain: Node = _overlay.get_node_or_null("BlurChain")
	_ok("scene: the overlay has the blur chain installed", chain != null)
	_ok("dim: exists in the HUD, hidden, 35% black, ignores the mouse",
		_dim != null and not _dim.visible
			and is_equal_approx(_dim.color.a, 0.35)
			and _dim.color.r == 0.0 and _dim.color.g == 0.0 and _dim.color.b == 0.0
			and _dim.mouse_filter == Control.MOUSE_FILTER_IGNORE)
	_ok("dim: draws after the hotbar and before the inventory",
		_dim != null and _hotbar != null
			and _dim.get_index() > _hotbar.get_index()
			and _dim.get_index() < _inventory.get_index()
			and _dim.get_parent() == _inventory.get_parent(),
		"hotbar %d, dim %d, inventory %d" % [_hotbar.get_index() if _hotbar else -1,
			_dim.get_index() if _dim else -1, _inventory.get_index()])
	var vignette_material := _vignette.material as ShaderMaterial if _vignette != null else null
	_ok("vignette: exists hidden, ignores the mouse, edge shader at 0.62 / 0.30",
		_vignette != null and not _vignette.visible
			and _vignette.mouse_filter == Control.MOUSE_FILTER_IGNORE
			and vignette_material != null and vignette_material.shader != null
			and vignette_material.shader.resource_path == "res://assets/shaders/inventory_vignette.gdshader"
			and is_equal_approx(float(vignette_material.get_shader_parameter("vignette_start")), 0.62)
			and is_equal_approx(float(vignette_material.get_shader_parameter("vignette_alpha")), 0.30))
	_ok("vignette: draws after the dim and before the inventory",
		_vignette != null and _dim != null
			and _vignette.get_index() > _dim.get_index()
			and _vignette.get_index() < _inventory.get_index(),
		"dim %d, vignette %d, inventory %d" % [_dim.get_index() if _dim else -1,
			_vignette.get_index() if _vignette else -1, _inventory.get_index()])
	var shadow_scene_material := _shadow.material as ShaderMaterial if _shadow != null else null
	_ok("shadow: exists hidden, ignores the mouse, soft dark shader",
		_shadow != null and not _shadow.visible
			and _shadow.mouse_filter == Control.MOUSE_FILTER_IGNORE
			and shadow_scene_material != null and shadow_scene_material.shader != null
			and shadow_scene_material.shader.resource_path == "res://assets/shaders/inventory_shadow.gdshader"
			and is_equal_approx(float(shadow_scene_material.get_shader_parameter("shadow_alpha")), 0.3375))
	_ok("shadow: draws after the vignette and before the inventory",
		_shadow != null and _vignette != null
			and _shadow.get_index() > _vignette.get_index()
			and _shadow.get_index() < _inventory.get_index(),
		"vignette %d, shadow %d, inventory %d" % [_vignette.get_index() if _vignette else -1,
			_shadow.get_index() if _shadow else -1, _inventory.get_index()])
	_preview = _inventory.get_node_or_null("PreviewViewport") as SubViewport
	var preview_body: Node = _preview.get_node_or_null("PreviewPlayer") if _preview != null else null
	var preview_camera := (_preview.get_node_or_null("PreviewCamera") as Camera3D) if _preview != null else null
	_ok("preview: a transparent viewport, orthographic camera, frozen body",
		_preview != null and _preview.transparent_bg
			and preview_camera != null and preview_camera.projection == Camera3D.PROJECTION_ORTHOGONAL
			and preview_camera.size > 1.0
			and preview_body != null and preview_body.get_class() == "PlayerModel"
			and bool(preview_body.get("skip_head_look"))
			and _preview.render_target_update_mode == SubViewport.UPDATE_DISABLED)

	_start_on = bool(_overlay.is_enabled(BLUR_ID))
	_start_amount = _amount()
	_start_radius = _radius()
	# The world's own settings, which opening the screen must not keep: a
	# strength and offset that are neither the screen's.
	_overlay.set_enabled(BLUR_ID, false)
	_overlay.set_value(BLUR_ID, "blur_amount", 0.3)
	_overlay.set_value(BLUR_ID, "blur_radius", 2.0)

	_inventory.call("_toggle_inventory")
	await process_frame
	var opened_on := bool(_overlay.is_enabled(BLUR_ID))
	var opened_values := is_equal_approx(_amount(), WANT_STRENGTH) \
		and is_equal_approx(_radius(), WANT_OFFSET)
	_ok("open: the blur is on at strength 0.6 and offset 1.4",
		opened_on and opened_values,
		"on %s, %.2f / %.2f" % [opened_on, _amount(), _radius()])

	# The chain polls the overlay, so its materials are the same numbers one frame
	# later: this is the screen's blur, not just the row's state.
	var down := _overlay.get_node_or_null("blurDown1") as ColorRect
	var down_material: ShaderMaterial = null
	if down != null:
		down_material = down.material as ShaderMaterial
	var chain_ok := down_material != null \
		and is_equal_approx(float(down_material.get_shader_parameter("blur_amount")), WANT_STRENGTH) \
		and is_equal_approx(float(down_material.get_shader_parameter("blur_radius")), WANT_OFFSET)
	_ok("open: the chain's materials take the screen's numbers", chain_ok)
	_ok("open: the blur draws below the HUD, so the panel stays crisp",
		_blur_z() < _inventory.z_index,
		"blur %d, inventory %d" % [_blur_z(), _inventory.z_index])
	_ok("open: the 35% dim is up over the HUD, under the inventory",
		_dim != null and _dim.visible)
	_ok("open: the vignette is up too", _vignette != null and _vignette.visible)
	_ok("open: the shadow is up behind the panel", _shadow != null and _shadow.visible)
	var shadow_material := _shadow.material as ShaderMaterial
	var shadow_rect: Vector4 = shadow_material.get_shader_parameter("panel_rect")
	var ui_scale := float(root.get_node("UIScale").get("value"))
	var want_x := floorf((floorf(_inventory.size.x / ui_scale) - 218.0) * 0.5) * ui_scale
	var want_y := floorf((floorf(_inventory.size.y / ui_scale) - 207.0) * 0.5) * ui_scale
	_ok("open: the shadow takes the panel's rect and grows with the scale",
		is_equal_approx(shadow_rect.x, want_x) and is_equal_approx(shadow_rect.y, want_y)
			and is_equal_approx(shadow_rect.z, 218.0 * ui_scale)
			and is_equal_approx(shadow_rect.w, 207.0 * ui_scale)
			and is_equal_approx(float(shadow_material.get_shader_parameter("blur_px")), 10.0 * ui_scale)
			and is_equal_approx(float(shadow_material.get_shader_parameter("offset_px")), 2.0 * ui_scale)
			and (shadow_material.get_shader_parameter("viewport_size") as Vector2).is_equal_approx(_inventory.size),
		"rect %s, scale %.1f" % [shadow_rect, ui_scale])
	_ok("open: the player preview renders at the black field's size",
		_preview != null and _preview.render_target_update_mode == SubViewport.UPDATE_ALWAYS
			and _preview.size == Vector2i(roundi(33.0 * ui_scale), roundi(81.0 * ui_scale)),
		"size %s" % [_preview.size if _preview else Vector2i.ZERO])
	var preview_rect: Rect2 = _inventory.call("_preview_screen_rect", want_x, want_y)
	_ok("open: the preview sits in the black field",
		is_equal_approx(preview_rect.position.x, want_x + 40.0 * ui_scale)
			and is_equal_approx(preview_rect.position.y, want_y + 16.0 * ui_scale)
			and is_equal_approx(preview_rect.size.x, 33.0 * ui_scale)
			and is_equal_approx(preview_rect.size.y, 81.0 * ui_scale),
		"rect %s" % preview_rect)
	var preview_model := _preview.get_node_or_null("PreviewPlayer") as Node3D
	var preview_head: Node3D = preview_body.find_child("head", true, false) as Node3D
	_inventory.call("_turn_preview", preview_rect.get_center() + Vector2(40.0 * ui_scale, 40.0 * ui_scale))
	_ok("open: the body turns and the head looks at the cursor",
		preview_model != null and preview_model.rotation.y > 0.0
			and preview_head != null and preview_head.rotation.y > 0.0
			and preview_head.rotation.x > 0.0,
		"body %.1f, head %.1f yaw / %.1f pitch" % [
			rad_to_deg(preview_model.rotation.y) if preview_model else 0.0,
			rad_to_deg(preview_head.rotation.y) if preview_head else 0.0,
			rad_to_deg(preview_head.rotation.x) if preview_head else 0.0])
	_inventory.call("_turn_preview", preview_rect.get_center())
	if DisplayServer.get_name() != "headless":
		await RenderingServer.frame_post_draw
		var img := _preview.get_texture().get_image()
		var lit := 0
		var highest := -1
		var lowest := -1
		for y in range(img.get_height()):
			for x in range(img.get_width()):
				if img.get_pixel(x, y).a > 0.05:
					lit += 1
					if highest < 0:
						highest = y
					lowest = y
		_ok("open: the preview draws the body", lit > 0, "%d lit pixels" % lit)
		var body_middle := (highest + lowest) * 0.5 if highest >= 0 else -1.0
		_ok("open: the body is centred in the black field",
			highest >= 0 and absf(body_middle - (img.get_height() - 1) * 0.5) <= img.get_height() * 0.08,
			"lit rows %d..%d of %d" % [highest, lowest, img.get_height()])

	_inventory.call("_close_inventory")
	await process_frame
	var back_off := not bool(_overlay.is_enabled(BLUR_ID))
	var back_values := is_equal_approx(_amount(), 0.3) and is_equal_approx(_radius(), 2.0)
	_ok("close: the world's own blur state and numbers are back",
		back_off and back_values,
		"on %s, %.2f / %.2f" % [_overlay.is_enabled(BLUR_ID), _amount(), _radius()])
	_ok("close: the blur is back on its own layer", _blur_z() == 0, str(_blur_z()))
	_ok("close: the dim is down", _dim != null and not _dim.visible)
	_ok("close: the vignette is down", _vignette != null and not _vignette.visible)
	_ok("close: the shadow is down", _shadow != null and not _shadow.visible)
	_ok("close: the preview stops rendering",
		_preview != null and _preview.render_target_update_mode == SubViewport.UPDATE_DISABLED)

	# A blur the player had already switched on: the screen must put it back on,
	# not just switch it off.
	_overlay.set_enabled(BLUR_ID, true)
	_overlay.set_value(BLUR_ID, "blur_amount", 0.6)
	_overlay.set_value(BLUR_ID, "blur_radius", 1.5)
	_inventory.call("_toggle_inventory")
	await process_frame
	var again := bool(_overlay.is_enabled(BLUR_ID)) \
		and is_equal_approx(_amount(), WANT_STRENGTH) \
		and is_equal_approx(_radius(), WANT_OFFSET)
	_inventory.call("_close_inventory")
	await process_frame
	_ok("open over a blur that was already on: the screen's numbers, then the old ones",
		again and bool(_overlay.is_enabled(BLUR_ID))
			and is_equal_approx(_amount(), 0.6) and is_equal_approx(_radius(), 1.5),
		"%.2f / %.2f" % [_amount(), _radius()])

	# A hide that does not go through the toggle (the title menu and the chat
	# tools hide the HUD directly): the blur still must not outlive the screen.
	_inventory.call("_toggle_inventory")
	await process_frame
	_inventory.visible = false
	await process_frame
	_ok("hidden without the toggle: the blur goes back to how it was found",
		bool(_overlay.is_enabled(BLUR_ID)) and is_equal_approx(_amount(), 0.6)
			and is_equal_approx(_radius(), 1.5))

	# A show that is not an inventory open (the title menu restoring the HUD one
	# node at a time) must not blur the world. Close properly first, because the
	# forced hide above left the screen's own flag set.
	_inventory.call("_close_inventory")
	await process_frame
	_overlay.set_enabled(BLUR_ID, false)
	_overlay.set_value(BLUR_ID, "blur_amount", 0.4)
	_overlay.set_value(BLUR_ID, "blur_radius", 1.9)
	_inventory.visible = true
	await process_frame
	_ok("shown without an inventory open: no blur starts",
		not bool(_overlay.is_enabled(BLUR_ID))
			and is_equal_approx(_amount(), 0.4) and is_equal_approx(_radius(), 1.9))
	_ok("shown without an inventory open: no dim either",
		_dim != null and not _dim.visible)
	_ok("shown without an inventory open: no vignette either",
		_vignette != null and not _vignette.visible)
	_ok("shown without an inventory open: no shadow either",
		_shadow != null and not _shadow.visible)
	_ok("shown without an inventory open: the preview stays off",
		_preview != null and _preview.render_target_update_mode == SubViewport.UPDATE_DISABLED)

	# And the screen being opened while it is already visible still starts it:
	# `show()` is a no-op there, so the toggle has to start the blur itself.
	_inventory.call("_toggle_inventory")
	await process_frame
	_ok("open while already visible: the blur still starts",
		bool(_overlay.is_enabled(BLUR_ID)) and is_equal_approx(_amount(), WANT_STRENGTH)
			and is_equal_approx(_radius(), WANT_OFFSET))
	_inventory.call("_close_inventory")
	await process_frame
	_ok("close after that: the world's switch and numbers are back",
		not bool(_overlay.is_enabled(BLUR_ID))
			and is_equal_approx(_amount(), 0.4) and is_equal_approx(_radius(), 1.9))

	# A save while a screen borrows the pass has to write the player's Screen Blur, not the
	# panel's: this is the bug that made opening the menu or the inventory change it. The
	# inventory is up with its 0.6 / 1.4 on the pass; the world had 0.4 / 1.9 and the
	# switch off.
	_inventory.call("_toggle_inventory")
	await process_frame
	var menu: Control = main.get_node_or_null("HUD/SettingsMenu") as Control
	_ok("save: the menu is there to save from", menu != null)
	if menu != null:
		menu.call("_save_settings")
		var saved := _read_settings()
		_ok("save with the panel up: the player's blur is what lands in the file",
			saved != null
				and is_equal_approx(float(saved.get_value("shaders", "blur_blur_amount", -1.0)), 0.4)
				and is_equal_approx(float(saved.get_value("shaders", "blur_blur_radius", -1.0)), 1.9)
				and not bool(saved.get_value("shaders", "blur_enabled", true)),
			_settings_summary(saved))
	_inventory.call("_close_inventory")
	await process_frame
	# And with the panel down the live numbers are exactly what it writes.
	if menu != null:
		_overlay.set_value(BLUR_ID, "blur_amount", 0.35)
		menu.call("_save_settings")
		var live := _read_settings()
		_ok("save with the panel down: the live numbers are what lands in the file",
			live != null
				and is_equal_approx(float(live.get_value("shaders", "blur_blur_amount", -1.0)), 0.35),
			_settings_summary(live))

	# Leave the player's own Screen Blur as it was found; the menu saves on exit.
	_overlay.set_value(BLUR_ID, "blur_amount", _start_amount)
	_overlay.set_value(BLUR_ID, "blur_radius", _start_radius)
	_overlay.set_enabled(BLUR_ID, _start_on)
	_finish(0)


func _read_settings() -> ConfigFile:
	var cfg := ConfigFile.new()
	return cfg if cfg.load(SETTINGS_PATH) == OK else null


func _settings_summary(cfg: ConfigFile) -> String:
	if cfg == null:
		return "no settings file"
	return "amount %.2f, radius %.2f, on %s" % [
		float(cfg.get_value("shaders", "blur_blur_amount", -1.0)),
		float(cfg.get_value("shaders", "blur_blur_radius", -1.0)),
		str(bool(cfg.get_value("shaders", "blur_enabled", false)))]


func _finish(code: int) -> void:
	print("PROBE inventory blur: %d failure(s)" % _failures)
	quit(1 if _failures else code)
