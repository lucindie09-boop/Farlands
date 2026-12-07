extends Control

@onready var player_controller = get_node("/root/Main/Player")
var inventory_texture: Texture2D = null

const SLOT_SIZE = 48
const HOTBAR_SIZE = 9
const INVENTORY_SIZE = 27
const TOTAL_SLOTS = HOTBAR_SIZE + INVENTORY_SIZE
const MUNRO_FONT: Font = preload("res://assets/fonts/munro.ttf")
const UIShatter := preload("res://scripts/ui_shatter.gd")
# ItemNames and BlockIconArt are the native classes now (one name for the tooltip and
# the hotbar's held-item label, one way an icon comes apart).

# Slot grid geometry, measured from the #7e7d7d slot-background color.
# Only these 36 slots (hotbar + main inventory) have real data behind them --
# the flanking decorative slots do nothing.
const GRID_LEFT = 16
const SLOT_PITCH = 21
const SLOT_SIZE_PX = 18
const MAIN_GRID_TOP = 105
const HOTBAR_TOP = 173

# An item is 16 units across in every slot, whatever the slot art's inner box
# measures. Whole-unit destinations at every scale are what keep an item on the
# same grid as the panel behind it, and the icon renderer's size divides 16.
const ICON_SIZE_UNITS = 16

# The screen blur the inventory opens over the world: the same registry entry N
# toggles, at the screen's own strength and offset. They are constants rather
# than rows because they are what the screen looks like, not a setting of it.
const BLUR_ID := "blur"
const BLUR_STRENGTH := 0.6
const BLUR_OFFSET := 1.4

# The scrim the screen drops between the HUD and itself: 35% black over the
# hotbar, the bars and the world, with the inventory drawn above it and left at
# its own colour. It is a sibling inserted immediately before this node rather
# than a child, because a child would draw over the screen it is meant to be
# behind.
const DIM_ALPHA := 0.35

# The soft radial darkening of the outer band of the frame, over the scrim and
# under the panel. Its two numbers are the shader's own defaults; they are set
# on the material as well so the screen has one place to tune them.
const VIGNETTE_SHADER := preload("res://assets/shaders/inventory_vignette.gdshader")
const VIGNETTE_START := 0.62
const VIGNETTE_ALPHA := 0.30

# The soft halo behind the panel. In units, so it grows with the GUI scale: at
# scale 2 the blur is 20 px and the shadow sits 4 px lower than the panel.
const SHADOW_SHADER := preload("res://assets/shaders/inventory_shadow.gdshader")
const SHADOW_BLUR_UNITS := 10.0
const SHADOW_OFFSET_UNITS := 2.0
const SHADOW_ALPHA := 0.3375

# The black field in inventory.png (texture units) holds a live view of the
# player, the way the vanilla screen shows the character beside the crafting
# grid. It is the one rectangle in the art with no slots in it, so the viewport
# is drawn there, under the slots and under a dragged stack.
const PREVIEW_TX := 40.0
const PREVIEW_TY := 16.0
const PREVIEW_TW := 33.0
const PREVIEW_TH := 81.0
const PREVIEW_SCENE := preload("res://assets/models/player_model.tscn")
const PREVIEW_CAMERA_DIST := 38.0
# The preview is the vanilla screen's: an orthographic front view with the body
# turning toward the cursor. The reference distance and the turn are the
# screen's own proportions (mouse offset / 40 units, atan, then degrees), not a
# copy of an implementation: at the edges the body turns about 30 degrees, the
# way the vanilla player turns toward the pointer.
const PREVIEW_MOUSE_REF := 40.0
const PREVIEW_BODY_TURN := 20.0
const PREVIEW_HEAD_PITCH := 20.0
const PREVIEW_FIT := 1.06
# Drawn at about 86% of that fit: 5% steps down from the first 95% fit.
const PREVIEW_SCALE := 0.857375

# Crafting area geometry, measured from the #7e7d7e (input grid) and #7e7d7f
# (output) slot-background colors in the atlas. Inputs share the 18px box /
# 21px pitch used by the main grid; the output box is its own size.
const CRAFT_GRID_TX = [Vector2i(121, 37), Vector2i(142, 37), Vector2i(121, 58), Vector2i(142, 58)]
const CRAFT_OUT_TX = Rect2i(185, 48, 17, 17)
const CRAFT_FILL_BASE = Color(0.494118, 0.490196, 0.494118)   # #7e7d7e
const OUT_FILL_BASE = Color(0.494118, 0.490196, 0.498039)     # #7e7d7f

# Fill-key colors: pixels near FILL_BASE become FILL_HIGHLIGHT; everything
# else (frame/bevel outside the 18x18 box) is copied untouched.
const FILL_BASE = Color(0.494, 0.490, 0.490)       # #7e7d7d
const FILL_HIGHLIGHT = Color(0.612, 0.608, 0.608)  # #9c9b9b
const FILL_TOLERANCE = 0.012  # per channel, in 0..1 color space (~3/255)

var selected_slot = -1
var is_open = false
# The blur state the screen found on the overlay, put back when it closes: N can
# leave the blur on in the world and the Shaders page can leave its own numbers
# on the row, and closing the inventory must not overwrite either.
var _blur_active = false
var _blur_before_enabled = false
var _blur_before_amount = 0.2
var _blur_before_radius = 1.8
var _dim: ColorRect = null
var _vignette: ColorRect = null
var _shadow: ColorRect = null
var _preview: SubViewport = null
var _preview_texture: ViewportTexture = null
var _preview_model: Node3D = null
var _preview_head: Node3D = null
var _preview_head_base := Vector3.ZERO
var _preview_mouse := Vector2.INF
var _preview_rect := Rect2()
var hovered_slot = -1
var held_block_id = 0  # Stack held at the cursor (click-to-hold model)
var held_count = 0
var _hover_texture: Texture2D = null  # pre-built recolored hovered slot

# Crafting grid state (GUI-side; contents persist across open/close so items
# placed in the grid are never lost, even with a full inventory)
var craft_ids = [0, 0, 0, 0]        # 2x2 inputs, row-major block ids
var craft_counts = [0, 0, 0, 0]     # parallel counts for the grid
var craft_result_id = 0             # matched recipe preview for the output slot
var craft_result_count = 0
var _hovered_craft = -1             # 0..3 input cells, 4 output slot, -1 none
var _craft_hover_texture: Texture2D = null
var _out_hover_texture: Texture2D = null

# The icons that have been spent since the screen was last drawn, and the slot
# contents they were spent from: see scripts/ui_shatter.gd.
var _shards := UIShatter.new()
var _seen_ids: Array[int] = []
var _seen_counts: Array[int] = []

# Drag state
var _drag_button = -1  # which button is currently held, -1 if none
var _drag_shift = false  # shift state captured at press time
var _drag_last_slot = -1  # last slot a drag-action fired for
var _drag_last_craft = -1  # last crafting cell a drag-action fired for

func _ready():
	# Load the inventory texture
	inventory_texture = load("res://assets/textures/gui/inventory.png")
	texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	_hover_texture = _build_hover_texture(GRID_LEFT, MAIN_GRID_TOP, SLOT_SIZE_PX, SLOT_SIZE_PX, FILL_BASE)
	_craft_hover_texture = _build_hover_texture(
			CRAFT_GRID_TX[0].x, CRAFT_GRID_TX[0].y, SLOT_SIZE_PX, SLOT_SIZE_PX, CRAFT_FILL_BASE)
	_out_hover_texture = _build_hover_texture(
			CRAFT_OUT_TX.position.x, CRAFT_OUT_TX.position.y,
			CRAFT_OUT_TX.size.x, CRAFT_OUT_TX.size.y, OUT_FILL_BASE)
	# The native body rewrites its rest pose (which includes the head) every frame
	# while skip_head_look is on, so this node has to process AFTER it to put the
	# cursor look back on top. Priority, not tree order: a parent processes first.
	process_priority = 10
	hide()
	# Deferred: this node's `_ready` runs while the HUD is still setting up its
	# children, and adding a sibling then is refused with "Parent node is busy".
	_build_overlays.call_deferred()
	_build_preview.call_deferred()
	# The blur follows the screen rather than the toggle calls: the title menu and
	# the chat tools hide this node directly, and a blur must not outlive the
	# screen it was opened for. Connected after the `hide()` above, so the screen
	# starting shut does not touch the overlay.
	visibility_changed.connect(_on_visibility_changed)

func _build_hover_texture(tx_x: int, tx_y: int, w: int, h: int, base: Color) -> Texture2D:
	# Recolor a slot-sized pixel copy of the real art: only pixels matching the
	# base fill color become FILL_HIGHLIGHT, leaving the frame and bevel ring
	# outside the box untouched.
	if not inventory_texture:
		return null
	var img = inventory_texture.get_image()
	var out = Image.create(w, h, false, Image.FORMAT_RGBA8)
	for y in range(h):
		for x in range(w):
			var px = img.get_pixel(tx_x + x, tx_y + y)
			if _is_fill_pixel(px, base, FILL_TOLERANCE):
				out.set_pixel(x, y, FILL_HIGHLIGHT)
			else:
				out.set_pixel(x, y, px)
	return ImageTexture.create_from_image(out)

func _is_fill_pixel(px: Color, base: Color, tolerance: float) -> bool:
	return absf(px.r - base.r) <= tolerance and absf(px.g - base.g) <= tolerance and absf(px.b - base.b) <= tolerance

func _input(event):
	# While the chat is open, E should type "e" into the chat box, not
	# toggle the inventory. Same for the crafting table menu (E closes that
	# container instead). Check first so the guard also covers ui_cancel.
	if player_controller and (player_controller.is_chat_open() or player_controller.is_settings_open()
			or player_controller.is_table_menu_open()):
		return
	if event.is_action_pressed("toggle_inventory"):
		_toggle_inventory()
	elif event.is_action_pressed("ui_cancel") and is_open:
		_close_inventory()
		get_viewport().set_input_as_handled()

func _toggle_inventory():
	if is_open:
		_close_inventory()
	else:
		is_open = true
		hovered_slot = -1
		_hovered_craft = -1
		_refresh_craft_result()
		show()
		# The signal above does this when the screen actually became visible; a
		# screen that was already visible (a HUD restore) has to be started here.
		_set_overlays(true)
		_update_shadow(_panel_rect())
		_blur_begin()
		_preview_mouse = Vector2.INF
		if _preview_model != null:
			_preview_model.rotation.y = 0.0
		if _preview_head != null:
			_preview_head.rotation = _preview_head_base
		player_controller.set_inventory_open(true)
		queue_redraw()

## Visibility is not the screen being open: the title menu hands the HUD back by
## showing nodes one by one, and a plain show of this one must not blur the
## world. Only an open screen starts the blur; any hide ends it, because the
## screen it was opened for is gone whether the toggle ran or not.
func _on_visibility_changed() -> void:
	if visible and is_open:
		_set_overlays(true)
		_update_shadow(_panel_rect())
		_blur_begin()
	elif not visible:
		_set_overlays(false)
		_blur_end()


## Both overlays are siblings just before this node, so they are drawn after
## everything the HUD put up before the inventory (the hotbar, the bars) and
## before the panel itself. A child would draw over the screen it is meant to sit
## behind. The scrim comes first so the vignette's black lands on top of it; both
## are black, so the order matters only for a reader of the tree.
func _build_overlays() -> void:
	if _dim != null:
		return
	var hud := get_parent()
	if hud == null:
		return
	_dim = ColorRect.new()
	_dim.name = "InventoryDim"
	_dim.color = Color(0.0, 0.0, 0.0, DIM_ALPHA)
	_dim.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_dim.set_anchors_preset(Control.PRESET_FULL_RECT)
	_dim.visible = false
	_vignette = ColorRect.new()
	_vignette.name = "InventoryVignette"
	_vignette.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_vignette.set_anchors_preset(Control.PRESET_FULL_RECT)
	_vignette.visible = false
	var vignette_material := ShaderMaterial.new()
	vignette_material.shader = VIGNETTE_SHADER
	vignette_material.set_shader_parameter("vignette_start", VIGNETTE_START)
	vignette_material.set_shader_parameter("vignette_alpha", VIGNETTE_ALPHA)
	_vignette.material = vignette_material
	_shadow = ColorRect.new()
	_shadow.name = "InventoryShadow"
	_shadow.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_shadow.set_anchors_preset(Control.PRESET_FULL_RECT)
	_shadow.visible = false
	var shadow_material := ShaderMaterial.new()
	shadow_material.shader = SHADOW_SHADER
	shadow_material.set_shader_parameter("shadow_alpha", SHADOW_ALPHA)
	_shadow.material = shadow_material
	hud.add_child(_dim)
	hud.add_child(_vignette)
	hud.add_child(_shadow)
	var at := get_index()
	hud.move_child(_dim, at)
	hud.move_child(_vignette, at + 1)
	hud.move_child(_shadow, at + 2)
	_update_shadow(_panel_rect())
	_set_overlays(is_open and visible)


func _set_overlays(on: bool) -> void:
	if _dim != null:
		_dim.visible = on
	if _vignette != null:
		_vignette.visible = on
	if _shadow != null:
		_shadow.visible = on
	if _preview != null:
		_preview.render_target_update_mode = (SubViewport.UPDATE_ALWAYS if on
			else SubViewport.UPDATE_DISABLED)


## The panel's rect in viewport pixels, the rectangle every HUD draw uses.
func _panel_rect() -> Rect2:
	if inventory_texture == null:
		return Rect2()
	var ui_scale := UIScale.value
	return Rect2(UIScale.centered_origin(size.x, inventory_texture.get_width()),
		UIScale.centered_origin(size.y, inventory_texture.get_height()),
		inventory_texture.get_width() * ui_scale, inventory_texture.get_height() * ui_scale)


## The shadow is drawn on the whole screen, so it only needs the panel's rect and
## the softness its shader should use; no second node follows the panel around.
func _update_shadow(panel: Rect2) -> void:
	if _shadow == null:
		return
	var shadow_material := _shadow.material as ShaderMaterial
	if shadow_material == null:
		return
	shadow_material.set_shader_parameter("viewport_size", size)
	shadow_material.set_shader_parameter("panel_rect", Vector4(panel.position.x, panel.position.y,
		panel.size.x, panel.size.y))
	shadow_material.set_shader_parameter("blur_px", SHADOW_BLUR_UNITS * UIScale.value)
	shadow_material.set_shader_parameter("offset_px", SHADOW_OFFSET_UNITS * UIScale.value)


## The player viewport: an isolated SubViewport with its own world (so the
## game's sun and fog do not touch it), a frozen copy of the body and a camera in
## front of it. Its texture is drawn into the panel's black field by `_draw`,
## which keeps it under the slots and under the stack being dragged; a TextureRect
## child would draw over both.
func _build_preview() -> void:
	if _preview != null:
		return
	_preview = SubViewport.new()
	_preview.name = "PreviewViewport"
	_preview.transparent_bg = true
	_preview.msaa_3d = Viewport.MSAA_4X
	_preview.render_target_update_mode = SubViewport.UPDATE_DISABLED
	_preview.size = Vector2i(roundi(PREVIEW_TW * UIScale.value), roundi(PREVIEW_TH * UIScale.value))
	add_child(_preview)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(1, 1, 1, 1)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(1, 1, 1, 1)
	env.ambient_light_energy = 0.35
	var world := World3D.new()
	world.environment = env
	_preview.world_3d = world
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.4
	sun.rotation_degrees = Vector3(-45, -35, 0)
	_preview.add_child(sun)
	var fill := DirectionalLight3D.new()
	fill.light_energy = 0.5
	fill.rotation_degrees = Vector3(70, 140, 0)
	_preview.add_child(fill)
	var model := PREVIEW_SCENE.instantiate() as Node3D
	model.name = "PreviewPlayer"
	model.scale = Vector3(0.9, 0.9, 0.9)
	_preview.add_child(model)
	_preview_model = model
	# A preview is a still, not a body idling in a window: skip_head_look also
	# stops the native pose driver, so the model stands exactly as authored.
	model.set("skip_head_look", true)
	_preview_head = model.find_child("head", true, false) as Node3D
	if _preview_head != null:
		_preview_head_base = _preview_head.rotation
	var center := Vector3(0, 16, 0)
	var total := AABB()
	var first := true
	for child in model.find_children("", "MeshInstance3D", true, false):
		var mi := child as MeshInstance3D
		if mi == null or mi.mesh == null:
			continue
		var box := mi.global_transform * mi.mesh.get_aabb()
		if first:
			total = box
			first = false
		else:
			total = total.merge(box)
	if not first:
		center = total.get_center()
	var camera := Camera3D.new()
	camera.name = "PreviewCamera"
	# Orthographic, straight on: the vanilla screen's preview has no perspective
	# (a nearer foot is not larger), and the tall field fits the whole body by
	# its width, leaving the margins top and bottom rather than cropping an arm.
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.near = 0.05
	camera.far = 200.0
	var aspect := PREVIEW_TW / PREVIEW_TH
	var across := maxf(total.size.x, total.size.z) * PREVIEW_FIT
	var down := total.size.y * PREVIEW_FIT
	camera.size = maxf(down, across / aspect) / PREVIEW_SCALE
	_preview.add_child(camera)
	# Centred vertically in the field: the camera looks at the body's own middle,
	# so the margins above the head and under the feet match.
	var target := Vector3(center.x, center.y, center.z)
	camera.look_at_from_position(target + Vector3(0.0, 0.0, PREVIEW_CAMERA_DIST), target, Vector3.UP)
	camera.make_current()
	_preview_texture = _preview.get_texture()
	_preview.render_target_update_mode = (SubViewport.UPDATE_ALWAYS if (is_open and visible)
		else SubViewport.UPDATE_DISABLED)


## Where the black field lands on screen, in the same pixels as the panel.
func _preview_screen_rect(texture_x: float, texture_y: float) -> Rect2:
	var s := UIScale.value
	return Rect2(texture_x + PREVIEW_TX * s, texture_y + PREVIEW_TY * s,
		PREVIEW_TW * s, PREVIEW_TH * s)


func _update_preview(rect: Rect2) -> void:
	_preview_rect = rect
	if _preview == null:
		return
	var px := Vector2i(maxi(1, roundi(rect.size.x)), maxi(1, roundi(rect.size.y)))
	if _preview.size != px:
		_preview.size = px


## The body and head turn toward the cursor: horizontal offset from the field's
## centre, atan by the screen's own 40-unit reference, then the vanilla-sized
## 20-degree body swing. The head gets its own 20 on top, so it turns twice as
## far as the body and pitches with the vertical offset. The mouse offset is in
## the inventory's pixels, so the reference scales with the GUI or the turn would
## get slower at a larger scale.
func _turn_preview(mouse: Vector2) -> void:
	_preview_mouse = mouse
	if _preview_model == null:
		return
	var offset := mouse.x - _preview_rect.get_center().x
	var turn := atan(offset / (PREVIEW_MOUSE_REF * UIScale.value)) * PREVIEW_BODY_TURN
	_preview_model.rotation.y = deg_to_rad(turn)
	_apply_head_look()


## Applied every frame, after the native body's rest write: the head's look is
## positional, not an event, and skip_head_look's rest pose would erase it.
func _apply_head_look() -> void:
	if _preview_head == null:
		return
	var center := _preview_rect.get_center()
	var reference := PREVIEW_MOUSE_REF * UIScale.value
	var mouse := _preview_mouse if _preview_mouse != Vector2.INF else center
	var yaw := atan((mouse.x - center.x) / reference) * PREVIEW_BODY_TURN
	var pitch := atan((mouse.y - center.y) / reference) * PREVIEW_HEAD_PITCH
	_preview_head.rotation = _preview_head_base + Vector3(deg_to_rad(pitch), deg_to_rad(yaw), 0.0)


func _blur_begin() -> void:
	var overlay := get_node_or_null("/root/Main/HUD/ShaderOverlay") as ShaderOverlay
	if overlay == null or _blur_active:
		return
	_blur_active = true
	_blur_before_enabled = overlay.is_enabled(BLUR_ID)
	_blur_before_amount = float(overlay.get_value(BLUR_ID, "blur_amount"))
	_blur_before_radius = float(overlay.get_value(BLUR_ID, "blur_radius"))
	# Values first, then the switch: the first frame the screen is up is already
	# the screen's own blur rather than one frame of the world's. The chain drops
	# under the HUD before the switch so the inventory and the rest of the HUD are
	# never painted by it, and it records the player's own numbers before the screen's
	# replace them: a settings save taken while the screen is up has to write those.
	var chain := overlay.get_node_or_null(NodePath("BlurChain"))
	if chain != null:
		chain.call("begin_panel_blur", BLUR_STRENGTH, BLUR_OFFSET)
	overlay.set_value(BLUR_ID, "blur_amount", BLUR_STRENGTH)
	overlay.set_value(BLUR_ID, "blur_radius", BLUR_OFFSET)
	if chain != null:
		chain.call("set_under_hud", true)
	overlay.set_enabled(BLUR_ID, true)


func _blur_end() -> void:
	if not _blur_active:
		return
	var overlay := get_node_or_null("/root/Main/HUD/ShaderOverlay") as ShaderOverlay
	_blur_active = false
	if overlay == null:
		return
	# Hand back the player's own state, which is the one taken before the screen ran unless
	# they replaced it while the screen was up (see blur_chain.player_blur_state).
	var chain := overlay.get_node_or_null(NodePath("BlurChain"))
	var state: Dictionary = chain.call("player_blur_state") if chain != null else {}
	if state.is_empty():
		overlay.set_value(BLUR_ID, "blur_amount", _blur_before_amount)
		overlay.set_value(BLUR_ID, "blur_radius", _blur_before_radius)
		overlay.set_enabled(BLUR_ID, _blur_before_enabled)
	else:
		overlay.set_value(BLUR_ID, "blur_amount", float(state["blur_amount"]))
		overlay.set_value(BLUR_ID, "blur_radius", float(state["blur_radius"]))
		overlay.set_enabled(BLUR_ID, bool(state["enabled"]))
	if chain != null:
		chain.call("end_panel_blur")
		chain.call("set_under_hud", false)


func _close_inventory():
	is_open = false
	tooltip_text = ""
	# Clear drag state to prevent stuck drags surviving close/reopen
	_drag_button = -1
	_drag_shift = false
	_drag_last_slot = -1
	_drag_last_craft = -1
	_hovered_craft = -1
	hide()
	_set_overlays(false)
	_blur_end()
	player_controller.set_inventory_open(false)
	queue_redraw()

func _process(delta):
	# Redraw while holding so the held stack follows the mouse; hover
	# highlight updates are driven by InputEventMouseMotion in _gui_input.
	if is_open and _is_holding():
		queue_redraw()
	if not is_open:
		# Nothing here is drawn while the screen is shut, so a stack that was
		# spent in the meantime is only remembered, not thrown.
		_shards.clear()
		_track_slots(false)
		return
	_apply_head_look()
	if _track_slots(true):
		queue_redraw()
	# The pixels are moving for as long as they exist, so their fall alone keeps
	# the redraw gate open.
	if _shards.advance(delta):
		queue_redraw()

# ============================================================================
# DATA/STATE MANAGEMENT
# ============================================================================

func _slot_screen_rect(slot_index: int, texture_x: float, texture_y: float) -> Rect2:
	var col: int
	var row_top_px: float
	if slot_index < HOTBAR_SIZE:
		col = slot_index
		row_top_px = HOTBAR_TOP
	else:
		var i = slot_index - HOTBAR_SIZE
		col = i % 9
		row_top_px = MAIN_GRID_TOP + int(i / 9.0) * SLOT_PITCH
	var x = texture_x + (GRID_LEFT + col * SLOT_PITCH) * UIScale.value
	var y = texture_y + row_top_px * UIScale.value
	var s = SLOT_SIZE_PX * UIScale.value
	return Rect2(x, y, s, s)

func _draw():
	if not player_controller:
		return
	
	# Draw inventory background
	if inventory_texture:
		var texture_width = inventory_texture.get_width()
		var texture_height = inventory_texture.get_height()
		var ui_scale = UIScale.value  # Match hotbar scaling
		var scaled_width = texture_width * ui_scale
		var scaled_height = texture_height * ui_scale
		var texture_x = UIScale.centered_origin(size.x, texture_width)
		var texture_y = UIScale.centered_origin(size.y, texture_height)
		_update_shadow(Rect2(texture_x, texture_y, scaled_width, scaled_height))
		draw_texture_rect(inventory_texture, Rect2(texture_x, texture_y, scaled_width, scaled_height), false)
		var preview_rect := _preview_screen_rect(texture_x, texture_y)
		_update_preview(preview_rect)
		if _preview_texture != null:
			draw_texture_rect(_preview_texture, preview_rect, false)
		
		# Draw all real slots (hotbar + main inventory) via shared geometry
		for i in range(TOTAL_SLOTS):
			var rect = _slot_screen_rect(i, texture_x, texture_y)
			_draw_slot(rect.position.x, rect.position.y, rect.size.x, rect.size.y, i, i < HOTBAR_SIZE)
		
		# Crafting grid inputs + output preview
		for i in range(4):
			var crect = _craft_slot_rect(i, Vector2(texture_x, texture_y))
			_draw_craft_cell(crect.position.x, crect.position.y, crect.size.x, crect.size.y,
					i, craft_ids[i], craft_counts[i], _craft_hover_texture)
		var orect = _craft_slot_rect(4, Vector2(texture_x, texture_y))
		_draw_craft_cell(orect.position.x, orect.position.y, orect.size.x, orect.size.y,
				4, craft_result_id, craft_result_count, _out_hover_texture)
	else:
		# Fallback: draw without texture
		_draw_fallback_inventory()
	
	# Spent icons' pixels: over the panel they came off, but UNDER the held stack
	# below. The stack follows the cursor and is the thing being dragged, so debris
	# painting over it hides the very item the player is moving -- which is what a
	# shatter falling in front of the cursor always looked like.
	_shards.draw(self)

	# Draw held stack following the mouse
	if _is_holding():
		var mouse_pos = get_local_mouse_position()
		var drag_size = ICON_SIZE_UNITS * UIScale.value
		
		# Try to get isometric block icon from BlockIconRenderer
		var icon_renderer = get_node_or_null("/root/BlockIconRenderer")
		var block_icon = null
		if icon_renderer != null:
			block_icon = icon_renderer.get_block_icon(held_block_id)
		
		if block_icon:
			draw_texture_rect(block_icon, Rect2(mouse_pos.x - drag_size/2, mouse_pos.y - drag_size/2, drag_size, drag_size), false)
		else:
			var block_texture = BlockTextures.get_texture(held_block_id)
			if block_texture:
				draw_texture_rect(block_texture, Rect2(mouse_pos.x - drag_size/2, mouse_pos.y - drag_size/2, drag_size, drag_size), false)
			else:
				var block_color = _get_block_color(held_block_id)
				draw_rect(Rect2(mouse_pos.x - drag_size/2, mouse_pos.y - drag_size/2, drag_size, drag_size), block_color)
		if held_count > 1:
			_draw_item_count(str(held_count), mouse_pos.x + drag_size / 2, mouse_pos.y + drag_size / 2, drag_size)

## Every slot's contents, and any slot whose stack has just gone empty throws the
## icon it was drawn as, from the box it was drawn in. `spend` is false where the
## screen is only catching up (it was shut while the item was spent): then the
## counts are remembered without a burst.
func _track_slots(spend: bool) -> bool:
	if _seen_counts.size() != TOTAL_SLOTS:
		_seen_counts.resize(TOTAL_SLOTS)
		_seen_ids.resize(TOTAL_SLOTS)
		for i in range(TOTAL_SLOTS):
			_seen_counts[i] = -1
			_seen_ids[i] = -1
	var changed := false
	for i in range(TOTAL_SLOTS):
		var block_id: int
		var count: int
		if i < HOTBAR_SIZE:
			block_id = player_controller.get_hotbar_slot_block_id(i)
			count = player_controller.get_hotbar_slot_count(i)
		else:
			block_id = player_controller.get_inventory_slot_block_id(i - HOTBAR_SIZE)
			count = player_controller.get_inventory_slot_count(i - HOTBAR_SIZE)
		if block_id != _seen_ids[i] or count != _seen_counts[i]:
			if spend and _seen_counts[i] > 0 and count == 0 and _seen_ids[i] > 0:
				_spend_slot(i, _seen_ids[i])
			_seen_ids[i] = block_id
			_seen_counts[i] = count
			changed = true
	return changed

## Throw `block_id`'s icon from the box slot `slot` draws it in.
func _spend_slot(slot: int, block_id: int) -> void:
	if inventory_texture == null:
		return
	var pixels := BlockIconArt.pixels(block_id)
	if pixels["mask"].is_empty():
		return
	var ui_scale = UIScale.value
	var origin := Vector2(UIScale.centered_origin(size.x, inventory_texture.get_width()),
		UIScale.centered_origin(size.y, inventory_texture.get_height()))
	_burst_from(pixels, BlockIconArt.icon_rect(_slot_screen_rect(slot, origin.x, origin.y), ui_scale), ui_scale, UIShatter.SPEND, UIShatter.Surface.box(_slot_screen_rect(slot, origin.x, origin.y)))

## The same for one of the crafting boxes (0..3 inputs, 4 the output preview).
func _spend_craft_cell(cell: int, block_id: int) -> void:
	if inventory_texture == null:
		return
	var pixels := BlockIconArt.pixels(block_id)
	if pixels["mask"].is_empty():
		return
	var ui_scale = UIScale.value
	var origin := Vector2(UIScale.centered_origin(size.x, inventory_texture.get_width()),
		UIScale.centered_origin(size.y, inventory_texture.get_height()))
	var rect := _craft_slot_rect(cell, origin)
	# An input cell's debris lands on the grid they are drawn in; the output
	# preview is outside that grid, so its own cell is its floor.
	var landing := rect if cell == 4 else _craft_grid_bounds(origin)
	_burst_from(pixels, BlockIconArt.icon_rect(rect, ui_scale), ui_scale, 1.0, UIShatter.Surface.box(landing))

## The box the 2x2 crafting grid's own debris stays in: the four input cells
## together. A craft's cells come apart in the same box they are drawn in, so the
## pieces land on the grid's own bottom edge instead of falling through the menu.
## The output preview is outside this -- it sits to the right of the grid -- so it
## keeps its own cell as its floor.
func _craft_grid_bounds(origin: Vector2) -> Rect2:
	var box: Rect2
	for i in range(4):
		var cell := _craft_slot_rect(i, origin)
		box = cell if box.size == Vector2.ZERO else box.merge(cell)
	return box

func _burst_from(pixels: Dictionary, icon: Rect2, ui_scale: float, intensity := 1.0, surface: UIShatter.Surface = null) -> void:
	_shards.burst(pixels["mask"], pixels["art"], icon.position, ui_scale,
		Color.WHITE, 0.0, pixels["colours"], intensity, surface)

func _draw_slot(x, y, width, height, slot_index, is_hotbar):
	var block_id = 0
	var count = 0
	
	if is_hotbar:
		block_id = player_controller.get_hotbar_slot_block_id(slot_index)
		count = player_controller.get_hotbar_slot_count(slot_index)
	else:
		var main_slot_index = slot_index - HOTBAR_SIZE
		block_id = player_controller.get_inventory_slot_block_id(main_slot_index)
		count = player_controller.get_inventory_slot_count(main_slot_index)
	
	# Hover highlight: pixel-copy of the slot box with only #7e7d7d fill pixels
	# recolored to #9c9b9b, so the frame/bevel around the fill is left alone.
	if hovered_slot == slot_index and _hover_texture:
		draw_texture_rect(_hover_texture, Rect2(x, y, width, height), false)
	
	# Draw block icon if slot has blocks
	if block_id > 0 && count > 0:
		# Try to get isometric block icon from BlockIconRenderer
		var icon_renderer = get_node_or_null("/root/BlockIconRenderer")
		var block_icon = null
		if icon_renderer != null:
			block_icon = icon_renderer.get_block_icon(block_id)
		
		if block_icon:
			var icon_size = ICON_SIZE_UNITS * UIScale.value
			var icon_x = x + (width - icon_size) / 2.0
			var icon_y = y + (height - icon_size) / 2.0
			draw_texture_rect(block_icon, Rect2(icon_x, icon_y, icon_size, icon_size), false)
		else:
			# Fallback to block texture
			var block_texture = BlockTextures.get_texture(block_id)
			if block_texture:
				var icon_size = ICON_SIZE_UNITS * UIScale.value
				var icon_x = x + (width - icon_size) / 2.0
				var icon_y = y + (height - icon_size) / 2.0
				draw_texture_rect(block_texture, Rect2(icon_x, icon_y, icon_size, icon_size), false)
			else:
				# Fallback to colored rectangle
				var block_color = _get_block_color(block_id)
				var icon_size = ICON_SIZE_UNITS * UIScale.value
				var icon_x = x + (width - icon_size) / 2.0
				var icon_y = y + (height - icon_size) / 2.0
				draw_rect(Rect2(icon_x, icon_y, icon_size, icon_size), block_color)
		
		# Draw count text
		if count > 1:
			_draw_item_count(str(count), x + width, y + height, width)

func _draw_craft_cell(x, y, width, height, cslot, block_id, count, hover_tex: Texture2D):
	# Hover highlight for the crafting cells uses their own pre-built
	# recolored copies keyed on the #7e7d7e / #7e7d7f fill colors.
	if _hovered_craft == cslot and hover_tex:
		draw_texture_rect(hover_tex, Rect2(x, y, width, height), false)
	
	# Draw block icon if the cell has items
	if block_id > 0 and count > 0:
		# Try to get isometric block icon from BlockIconRenderer
		var icon_renderer = get_node_or_null("/root/BlockIconRenderer")
		var block_icon = null
		if icon_renderer != null:
			block_icon = icon_renderer.get_block_icon(block_id)
		
		if block_icon:
			var icon_size = ICON_SIZE_UNITS * UIScale.value
			draw_texture_rect(block_icon,
					Rect2(x + (width - icon_size) / 2.0, y + (height - icon_size) / 2.0, icon_size, icon_size), false)
		else:
			var block_texture = BlockTextures.get_texture(block_id)
			if block_texture:
				var icon_size = ICON_SIZE_UNITS * UIScale.value
				draw_texture_rect(block_texture,
						Rect2(x + (width - icon_size) / 2.0, y + (height - icon_size) / 2.0, icon_size, icon_size), false)
			else:
				var block_color = _get_block_color(block_id)
				var icon_size = ICON_SIZE_UNITS * UIScale.value
				draw_rect(Rect2(x + (width - icon_size) / 2.0, y + (height - icon_size) / 2.0, icon_size, icon_size), block_color)
		if count > 1:
			_draw_item_count(str(count), x + width, y + height, width)

func _draw_fallback_inventory():
	var slot_width = SLOT_SIZE
	var slot_height = SLOT_SIZE
	var slot_spacing = 4
	
	# Calculate starting position to center the inventory
	var hotbar_width = HOTBAR_SIZE * slot_width + (HOTBAR_SIZE - 1) * slot_spacing
	var inv_width = hotbar_width
	var inv_height = 4 * slot_height + 3 * slot_spacing  # 4 rows
	var start_x = (size.x - inv_width) / 2
	var start_y = (size.y - inv_height) / 2
	
	# Draw all slots
	for i in range(TOTAL_SLOTS):
		var row = int(i / 9.0)
		var col = i % 9
		var slot_x = start_x + col * (slot_width + slot_spacing)
		var slot_y = start_y + row * (slot_height + slot_spacing)
		
		var is_hotbar = i < HOTBAR_SIZE
		_draw_slot(slot_x, slot_y, slot_width, slot_height, i, is_hotbar)

func _draw_item_count(count_text: String, right_x: float, bottom_y: float, slot_size: float) -> void:
	# draw_string positions the BASELINE at pos (not the text box corner), and
	# horizontal alignment is ignored when width is -1, so back the position off
	# by the text's measured width and font descent to pin the glyphs inside the
	# slot's bottom-right corner.
	var font_size = int(round(slot_size * 0.5))       # half the slot's height, in units
	# One unit of inset, so the label sits on the same grid as the slot it is on.
	var margin = maxf(1.0, UIScale.value)
	var text_width = MUNRO_FONT.get_string_size(count_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x
	var descent = MUNRO_FONT.get_descent(font_size)
	var pos = Vector2(right_x - margin - text_width, bottom_y - margin - descent)
	var shadow = Vector2(margin, margin)
	draw_string(MUNRO_FONT, pos + shadow, count_text,
				HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(0.09, 0.09, 0.09))
	draw_string(MUNRO_FONT, pos, count_text,
				HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color.WHITE)

func _get_block_color(block_id: int) -> Color:
	# Fallback color mapping for when textures aren't available
	match block_id:
		1: return Color(0.5, 0.5, 0.5)  # Stone
		2: return Color(0.6, 0.4, 0.2)  # Dirt
		3: return Color(0.2, 0.6, 0.2)  # Grass
		4: return Color(0.8, 0.8, 0.7)  # Sand
		5: return Color(0.4, 0.4, 0.5)  # Water
		6: return Color(0.3, 0.3, 0.2)  # Wood
		7: return Color(0.2, 0.5, 0.2)  # Leaves
		8: return Color(0.4, 0.4, 0.4)  # Gravel
		_: return Color(0.5, 0.5, 0.5)  # Default gray

## The item under the pointer, as the vanilla tooltip: its name.
##
## The whole inventory is ONE control, so the hovered slot's name is that
## control's own `tooltip_text` rather than one control per slot; the `Tooltips`
## layer reads it and draws the box beside the pointer.
func _update_tooltip(slot: int, cslot: int) -> void:
	# Nothing is under the pointer while a stack rides the cursor or a drag is
	# running: that is the stack in hand, not the slot's own item.
	if (held_block_id > 0 and held_count > 0) or _drag_button >= 0:
		tooltip_text = ""
		return
	if cslot >= 0:
		var is_output := cslot == 4
		var craft_id: int = craft_result_id if is_output else int(craft_ids[cslot])
		var craft_count: int = craft_result_count if is_output else int(craft_counts[cslot])
		tooltip_text = _tooltip_for(craft_id, craft_count)
		return
	if slot < 0:
		tooltip_text = ""
		return
	var is_hotbar := slot < HOTBAR_SIZE
	var index := slot if is_hotbar else slot - HOTBAR_SIZE
	var block_id: int = player_controller.get_hotbar_slot_block_id(index) if is_hotbar \
			else player_controller.get_inventory_slot_block_id(index)
	var count: int = player_controller.get_hotbar_slot_count(index) if is_hotbar \
			else player_controller.get_inventory_slot_count(index)
	tooltip_text = _tooltip_for(block_id, count)

## Minecraft's own tooltip palette (minecraft.wiki/w/Tooltip): a common item's name is white,
## an attribute's value is #447FFF, and the "When in main hand:" slot header and the other prose
## are grey. A RichTextLabel draws them (`scripts/tooltips.gd`), so the tags below are the colour.
const TOOLTIP_NAME := "#ffffff"
const TOOLTIP_STAT := "#447fff"
const TOOLTIP_NOTE := "#aaaaaa"


## A slot's tooltip: what the item is called, then the attack damage it states, in Minecraft's
## own shape - the name, a "When in main hand:" header, and the value in the attribute blue.
## A tool's class, tier and break speed are the registry's but are not drawn: they pick a
## block's mining rule, they do not say what the item does to a goblin.
##
## Every number is the registry's (`BlockTextures.get_item_stats`, from `data/items.json`
## "attack_damage"), so an edit to the data file is what changes a tooltip -- there is no
## second table of hand-tuned strings to drift from it. The line appears only when the item
## states that fact: a stick claims no damage.
func _tooltip_for(block_id: int, count: int) -> String:
	if count <= 0:
		return ""
	var item_name := ItemNames.display_name(self, block_id)
	var lines := PackedStringArray(["[color=%s]%s[/color]" % [TOOLTIP_NAME, item_name]])
	var stats: Dictionary = BlockTextures.get_item_stats(block_id)
	var damage := float(stats.get("attack_damage", 0.0))
	if damage > 0.0:
		# The header names the slot the numbers apply from, exactly as vanilla's does; the value
		# keeps its leading space, which is where vanilla's indent comes from.
		lines.append("[color=%s]When in main hand:[/color]" % TOOLTIP_NOTE)
		lines.append("[color=%s] %s Attack Damage[/color]" % [TOOLTIP_STAT, _stat_number(damage)])
	return "\n".join(lines)


## 5.0 reads "5" and 4.5 reads "4.5": a whole stat should not carry a decimal.
func _stat_number(value: float) -> String:
	return str(int(round(value))) if is_equal_approx(value, round(value)) else str(value)

func _gui_input(event):
	if not is_open:
		return
	
	if event is InputEventMouseMotion:
		_turn_preview(event.position)
		var cslot = _craft_slot_at_position(event.position)
		if cslot != _hovered_craft:
			_hovered_craft = cslot
			queue_redraw()
		var slot = _slot_at_position(event.position)
		if slot != hovered_slot:
			hovered_slot = slot
			queue_redraw()
		_update_tooltip(slot, cslot)
		
		# Check for drag action: armed button and slot changed since last action
		if _drag_button >= 0 and slot != _drag_last_slot:
			if slot >= 0:  # Only fire when entering a slot, not when leaving to background
				_handle_drag_action(slot)
			_drag_last_slot = slot
		
		# Same sweep logic for the crafting cells (tracked separately so a
		# single drag can cross both zones without re-firing)
		if _drag_button >= 0:
			if cslot >= 0 and cslot != _drag_last_craft:
				if cslot < 4:  # No drag actions on the output cell
					_handle_craft_drag_action(cslot)
					_drag_last_craft = cslot
			elif cslot < 0:
				_drag_last_craft = -1
	
	elif event is InputEventMouseButton:
		var slot = _slot_at_position(event.position)
		var cslot = _craft_slot_at_position(event.position)

		if event.pressed:
			# Crafting area takes precedence (never overlaps regular slots)
			if cslot >= 0:
				if cslot == 4:
					if event.button_index == MOUSE_BUTTON_LEFT or event.button_index == MOUSE_BUTTON_RIGHT:
						_take_craft_output(
								event.button_index == MOUSE_BUTTON_LEFT and Input.is_key_pressed(KEY_SHIFT))
				elif event.button_index == MOUSE_BUTTON_LEFT:
					_left_click_craft_input(cslot)
					_drag_button = MOUSE_BUTTON_LEFT
					_drag_shift = Input.is_key_pressed(KEY_SHIFT)
					_drag_last_craft = cslot
				elif event.button_index == MOUSE_BUTTON_RIGHT:
					_right_click_craft_input(cslot)
					_drag_button = MOUSE_BUTTON_RIGHT
					_drag_shift = Input.is_key_pressed(KEY_SHIFT)
					_drag_last_craft = cslot
				elif event.button_index == MOUSE_BUTTON_WHEEL_UP or event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
					_handle_craft_scroll_transfer(cslot, event)
				return  # No double-click gather over crafting

			# Handle mouse wheel events first (before any drag-arming logic)
			if event.button_index == MOUSE_BUTTON_WHEEL_UP or event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
				if slot >= 0:
					_handle_scroll_transfer(slot, event)
				return  # Don't process wheel events as drag buttons

			# Button press: stash drag state and run existing single-click behavior
			if slot >= 0:
				# Handle double-click gather (second press of double-click)
				if event.button_index == MOUSE_BUTTON_LEFT and event.double_click and _is_holding():
					_collect_all_matching()
					return  # Skip normal click handling for this second press

				_drag_button = event.button_index
				_drag_shift = Input.is_key_pressed(KEY_SHIFT)
				_drag_last_slot = slot

				if event.button_index == MOUSE_BUTTON_LEFT:
					_left_click_slot(slot)
				elif event.button_index == MOUSE_BUTTON_RIGHT:
					_right_click_slot(slot)
		else:
			# Button release: ALWAYS clear drag state, wherever it lands --
			# swallowing releases over the crafting area left drags stuck on.
			if event.button_index == _drag_button:
				_drag_button = -1
				_drag_shift = false
				_drag_last_slot = -1
				_drag_last_craft = -1

func _slot_at_position(pos: Vector2) -> int:
	if not inventory_texture:
		return -1
	var texture_x = UIScale.centered_origin(size.x, inventory_texture.get_width())
	var texture_y = UIScale.centered_origin(size.y, inventory_texture.get_height())
	for i in range(TOTAL_SLOTS):
		if _slot_screen_rect(i, texture_x, texture_y).has_point(pos):
			return i
	return -1

func _craft_slot_rect(cslot: int, origin: Vector2) -> Rect2:
	# Screen-space rect for a crafting cell (0..3 inputs, 4 output)
	var tx: Vector2i
	var s: int
	if cslot < 4:
		tx = CRAFT_GRID_TX[cslot]
		s = SLOT_SIZE_PX
	else:
		tx = CRAFT_OUT_TX.position
		s = CRAFT_OUT_TX.size.x
	var v = UIScale.value
	return Rect2(origin.x + tx.x * v, origin.y + tx.y * v, s * v, s * v)

func _craft_slot_at_position(pos: Vector2) -> int:
	if not inventory_texture:
		return -1
	var origin = Vector2(
			UIScale.centered_origin(size.x, inventory_texture.get_width()),
			UIScale.centered_origin(size.y, inventory_texture.get_height()))
	for i in range(5):
		if _craft_slot_rect(i, origin).has_point(pos):
			return i
	return -1

func _is_holding() -> bool:
	return held_block_id > 0 and held_count > 0

func _clear_held():
	held_block_id = 0
	held_count = 0

func _left_click_slot(slot: int):
	selected_slot = slot
	if slot < HOTBAR_SIZE:
		player_controller.select_hotbar_slot(slot)
	
	# Handle shift-click quick-transfer
	if Input.is_key_pressed(KEY_SHIFT):
		_quick_transfer_slot(slot)
		return
	
	var slot_id = _get_slot_block_id(slot)
	var slot_count = _get_slot_count(slot)
	
	if not _is_holding():
		# Pick up the whole stack
		if slot_id > 0 and slot_count > 0:
			held_block_id = slot_id
			held_count = slot_count
			_set_slot(slot, 0, 0)
	else:
		if slot_id == 0:
			# Empty slot: place the entire held stack
			_set_slot(slot, held_block_id, held_count)
			_clear_held()
		elif slot_id == held_block_id:
			# Same block: merge up to 64, overflow stays in hand
			var merged = held_count + slot_count
			if merged <= 64:
				_set_slot(slot, held_block_id, merged)
				_clear_held()
			else:
				_set_slot(slot, held_block_id, 64)
				held_count = merged - 64
		else:
			# Different block: swap the two stacks
			_set_slot(slot, held_block_id, held_count)
			held_block_id = slot_id
			held_count = slot_count
	queue_redraw()

func _right_click_slot(slot: int):
	var slot_id = _get_slot_block_id(slot)
	var slot_count = _get_slot_count(slot)
	
	if not _is_holding():
		# Pick up half the stack (rounded up), leave the rest
		if slot_id > 0 and slot_count > 0:
			var pick = int((slot_count + 1) / 2.0)
			held_block_id = slot_id
			held_count = pick
			var rest = slot_count - pick
			if rest <= 0:
				_set_slot(slot, 0, 0)
			else:
				_set_slot(slot, slot_id, rest)
	else:
		# Place one item using shared helper (same logic as RMB drag)
		_try_place_one(slot)
	queue_redraw()

func _get_slot_block_id(slot_index: int) -> int:
	if slot_index < HOTBAR_SIZE:
		return player_controller.get_hotbar_slot_block_id(slot_index)
	return player_controller.get_inventory_slot_block_id(slot_index - HOTBAR_SIZE)

func _get_slot_count(slot_index: int) -> int:
	if slot_index < HOTBAR_SIZE:
		return player_controller.get_hotbar_slot_count(slot_index)
	return player_controller.get_inventory_slot_count(slot_index - HOTBAR_SIZE)

func _set_slot(slot_index: int, block_id: int, count: int):
	if slot_index < HOTBAR_SIZE:
		player_controller.set_hotbar_slot(slot_index, block_id, count)
	else:
		player_controller.set_inventory_slot(slot_index - HOTBAR_SIZE, block_id, count)

func _is_hotbar_slot(slot: int) -> bool:
	return slot < HOTBAR_SIZE

func _handle_drag_action(slot: int):
	# Handle drag actions based on button and shift state
	# Shift has highest priority (explicit modifier overrides hold-based behaviors)
	if _drag_button == MOUSE_BUTTON_LEFT and _drag_shift:
		# Shift-drag quick-transfer: move to other zone
		_quick_transfer_slot(slot)
	elif _drag_button == MOUSE_BUTTON_RIGHT and _is_holding():
		# RMB drag-place: place 1 unit per slot entered
		_try_place_one(slot)
	elif _drag_button == MOUSE_BUTTON_LEFT and _is_holding():
		# LMB drag-collect: collect matching blocks from slot
		_try_collect_from_slot(slot)

func _try_place_one(slot: int) -> bool:
	# Shared helper for RMB place compatibility check
	# Returns true if placement succeeded, false if blocked
	if not _is_holding():
		return false
	
	var slot_id = _get_slot_block_id(slot)
	var slot_count = _get_slot_count(slot)
	
	# Can place if slot is empty or has same block with room
	if slot_id == 0:
		_set_slot(slot, held_block_id, 1)
		held_count -= 1
	elif slot_id == held_block_id and slot_count < 64:
		_set_slot(slot, slot_id, slot_count + 1)
		held_count -= 1
	else:
		return false  # Incompatible or full
	
	if held_count <= 0:
		_clear_held()
	
	queue_redraw()
	return true

func _try_collect_from_slot(slot: int):
	# LMB drag-collect: sweep as much as fits from matching slot
	if not _is_holding():
		return
	
	var slot_id = _get_slot_block_id(slot)
	var slot_count = _get_slot_count(slot)
	
	# Only collect if block matches
	if slot_id == held_block_id and slot_count > 0:
		var space_left = 64 - held_count
		if space_left > 0:
			var take = min(slot_count, space_left)
			held_count += take
			_set_slot(slot, slot_id, slot_count - take)
			queue_redraw()

func _quick_transfer_slot(slot: int):
	# Shift-click/drag: move stack to other zone
	var slot_id = _get_slot_block_id(slot)
	var slot_count = _get_slot_count(slot)
	
	if slot_id == 0 or slot_count == 0:
		return
	
	var is_source_hotbar = _is_hotbar_slot(slot)
	var source_is_hotbar = is_source_hotbar
	
	# Move as much as possible to the other zone
	var moved = _quick_transfer_to_zone(slot_id, slot_count, not source_is_hotbar)
	
	if moved > 0:
		var remaining = slot_count - moved
		if remaining <= 0:
			_set_slot(slot, 0, 0)
		else:
			_set_slot(slot, slot_id, remaining)
		queue_redraw()

func _quick_transfer_to_zone(block_id: int, count: int, target_is_hotbar: bool) -> int:
	# Move count of block_id to target zone (hotbar or main inventory)
	# Returns how many were actually moved
	var moved = 0
	var remaining = count
	
	# First, fill existing same-block slots in target zone
	var zone_size = HOTBAR_SIZE if target_is_hotbar else INVENTORY_SIZE
	var zone_offset = 0 if target_is_hotbar else HOTBAR_SIZE
	
	for i in range(zone_size):
		if remaining <= 0:
			break
		
		var slot_index = zone_offset + i
		var slot_id = _get_slot_block_id(slot_index)
		var slot_count = _get_slot_count(slot_index)
		
		if slot_id == block_id and slot_count < 64:
			var space = 64 - slot_count
			var add = min(remaining, space)
			_set_slot(slot_index, block_id, slot_count + add)
			moved += add
			remaining -= add
	
	# Then, put remainder in first empty slot
	if remaining > 0:
		for i in range(zone_size):
			if remaining <= 0:
				break
			
			var slot_index = zone_offset + i
			var slot_id = _get_slot_block_id(slot_index)
			
			if slot_id == 0:
				var add = min(remaining, 64)
				_set_slot(slot_index, block_id, add)
				moved += add
				remaining -= add
				break  # Only fill one empty slot
	
	return moved

func _handle_scroll_transfer(slot: int, event: InputEventMouseButton):
	# Scroll wheel quick-transfer between zones
	var slot_id = _get_slot_block_id(slot)
	var slot_count = _get_slot_count(slot)
	
	if event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
		# Scroll down: push 1 unit from hovered slot to other zone
		if slot_id > 0 and slot_count > 0:
			var is_source_hotbar = _is_hotbar_slot(slot)
			var moved = _quick_transfer_to_zone(slot_id, 1, not is_source_hotbar)
			if moved > 0:
				var remaining = slot_count - moved
				if remaining <= 0:
					_set_slot(slot, 0, 0)
				else:
					_set_slot(slot, slot_id, remaining)
				queue_redraw()
	
	elif event.button_index == MOUSE_BUTTON_WHEEL_UP:
		# Scroll up: pull 1 unit from other zone of same block type
		if slot_id > 0:
			# Only pull if slot has a block type to match against
			var is_source_hotbar = _is_hotbar_slot(slot)
			var source_is_hotbar = is_source_hotbar
			var target_is_hotbar = not source_is_hotbar
			
			# Search other zone for same block
			var zone_size = HOTBAR_SIZE if target_is_hotbar else INVENTORY_SIZE
			var zone_offset = 0 if target_is_hotbar else HOTBAR_SIZE
			
			for i in range(zone_size):
				var source_slot = zone_offset + i
				var source_id = _get_slot_block_id(source_slot)
				var source_count = _get_slot_count(source_slot)
				
				if source_id == slot_id and source_count > 0:
					# Found matching block, pull 1 unit
					var target_space = 64 - slot_count
					if target_space > 0:
						_set_slot(source_slot, source_id, source_count - 1)
						_set_slot(slot, slot_id, slot_count + 1)
						queue_redraw()
						break

func _collect_all_matching():
	# Double-click: sweep every slot (hotbar + main) matching the held block into the cursor stack
	if not _is_holding():
		return
	
	for i in range(TOTAL_SLOTS):
		if held_count >= 64:
			break
		
		var slot_id = _get_slot_block_id(i)
		var slot_count = _get_slot_count(i)
		
		if slot_id == held_block_id and slot_count > 0:
			var take = min(slot_count, 64 - held_count)
			held_count += take
			var remaining = slot_count - take
			if remaining <= 0:
				_set_slot(i, 0, 0)
			else:
				_set_slot(i, slot_id, remaining)
	
	# Also sweep matching stacks out of the crafting grid cells
	for i in range(4):
		if held_count >= 64:
			break
		if craft_ids[i] == held_block_id and craft_counts[i] > 0:
			var take = min(craft_counts[i], 64 - held_count)
			held_count += take
			craft_counts[i] -= take
			if craft_counts[i] <= 0:
				craft_ids[i] = 0
	
	if held_block_id > 0 and held_count > 0:
		_refresh_craft_result()
	queue_redraw()

# ============================================================================
# CRAFTING GRID
# ============================================================================

func _refresh_craft_result():
	# Query the C++ RecipeBook for whatever currently sits in the grid; an
	# unmatched grid, or one whose counts no longer cover the ingredients,
	# clears the output preview.
	var res = player_controller.match_recipe(
			PackedInt32Array(craft_ids), PackedInt32Array(craft_counts))
	if res and res.get("ok", false):
		craft_result_id = int(res["block_id"])
		craft_result_count = int(res["count"])
	else:
		craft_result_id = 0
		craft_result_count = 0

func _left_click_craft_input(cell: int):
	if Input.is_key_pressed(KEY_SHIFT):
		_shift_craft_input_to_inventory(cell)
		return
	var cell_id = craft_ids[cell]
	var cell_count = craft_counts[cell]
	if not _is_holding():
		# Pick up the whole stack from the cell
		if cell_id > 0 and cell_count > 0:
			held_block_id = cell_id
			held_count = cell_count
			craft_ids[cell] = 0
			craft_counts[cell] = 0
	elif cell_id == 0:
		# Empty cell: place the entire held stack
		craft_ids[cell] = held_block_id
		craft_counts[cell] = held_count
		_clear_held()
	elif cell_id == held_block_id:
		# Same block: merge up to 64, overflow stays in hand
		var merged = held_count + cell_count
		if merged <= 64:
			craft_counts[cell] = merged
			_clear_held()
		else:
			craft_counts[cell] = 64
			held_count = merged - 64
	else:
		# Different block: swap the two stacks
		craft_ids[cell] = held_block_id
		craft_counts[cell] = held_count
		held_block_id = cell_id
		held_count = cell_count
	_refresh_craft_result()
	queue_redraw()

func _right_click_craft_input(cell: int):
	var cell_id = craft_ids[cell]
	var cell_count = craft_counts[cell]
	if not _is_holding():
		# Pick up half the stack (rounded up), leave the rest
		if cell_id > 0 and cell_count > 0:
			var pick = int((cell_count + 1) / 2.0)
			held_block_id = cell_id
			held_count = pick
			var rest = cell_count - pick
			craft_counts[cell] = rest
			if rest <= 0:
				craft_ids[cell] = 0
	else:
		_craft_place_one(cell)
	_refresh_craft_result()
	queue_redraw()

func _handle_craft_drag_action(cell: int):
	# Mirror of _handle_drag_action for the crafting cells
	if _drag_button == MOUSE_BUTTON_RIGHT and _is_holding():
		# RMB drag-place: drop 1 unit per cell entered
		_craft_place_one(cell)
	elif _drag_button == MOUSE_BUTTON_LEFT and _drag_shift:
		# Shift-drag: return the cell's stack to the inventory
		_shift_craft_input_to_inventory(cell)
	elif _drag_button == MOUSE_BUTTON_LEFT and _is_holding():
		# LMB drag-collect: sweep matching blocks from the cell
		_craft_collect_from_cell(cell)

func _craft_place_one(cell: int) -> bool:
	if not _is_holding():
		return false
	var cell_id = craft_ids[cell]
	var cell_count = craft_counts[cell]
	if cell_id == 0:
		craft_ids[cell] = held_block_id
		craft_counts[cell] = 1
		held_count -= 1
	elif cell_id == held_block_id and cell_count < 64:
		craft_counts[cell] = cell_count + 1
		held_count -= 1
	else:
		return false
	if held_count <= 0:
		_clear_held()
	_refresh_craft_result()
	queue_redraw()
	return true

func _craft_collect_from_cell(cell: int):
	if not _is_holding():
		return
	var cell_id = craft_ids[cell]
	var cell_count = craft_counts[cell]
	if cell_id == held_block_id and cell_count > 0:
		var space_left = 64 - held_count
		if space_left > 0:
			var take = min(cell_count, space_left)
			held_count += take
			craft_counts[cell] = cell_count - take
			if craft_counts[cell] <= 0:
				craft_ids[cell] = 0
			_refresh_craft_result()
			queue_redraw()

func _handle_craft_scroll_transfer(cell: int, event: InputEventMouseButton):
	# Wheel over a crafting cell pushes/pulls 1 unit between it and the
	# inventory zones (hotbar first, then main), matching the slot behavior.
	var cell_id = craft_ids[cell]
	var cell_count = craft_counts[cell]
	
	if event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
		# Push 1 unit from the cell into the inventory
		if cell_id > 0 and cell_count > 0:
			var moved = _quick_transfer_to_zone(cell_id, 1, true)
			if moved == 0:
				moved = _quick_transfer_to_zone(cell_id, 1, false)
			if moved > 0:
				craft_counts[cell] -= 1
				if craft_counts[cell] <= 0:
					craft_ids[cell] = 0
				_refresh_craft_result()
				queue_redraw()
	
	elif event.button_index == MOUSE_BUTTON_WHEEL_UP:
		# Pull 1 matching unit out of the inventory into the cell
		if cell_id > 0:
			for zone in [[HOTBAR_SIZE, 0], [INVENTORY_SIZE, HOTBAR_SIZE]]:
				var zone_size: int = zone[0]
				var zone_offset: int = zone[1]
				for i in range(zone_size):
					var s = zone_offset + i
					if _get_slot_block_id(s) == cell_id and _get_slot_count(s) > 0:
						craft_counts[cell] += 1
						_set_slot(s, cell_id, _get_slot_count(s) - 1)
						_refresh_craft_result()
						queue_redraw()
						return

func _shift_craft_input_to_inventory(cell: int):
	# Shift-click a grid cell: return its stack to the inventory (hotbar first,
	# then main); anything that doesn't fit stays in the grid.
	var cell_id = craft_ids[cell]
	var cell_count = craft_counts[cell]
	if cell_id == 0 or cell_count == 0:
		return
	var moved = _quick_transfer_to_zone(cell_id, cell_count, true)
	if moved < cell_count:
		moved += _quick_transfer_to_zone(cell_id, cell_count - moved, false)
	if moved > 0:
		var remaining = cell_count - moved
		if remaining <= 0:
			craft_ids[cell] = 0
			craft_counts[cell] = 0
		else:
			craft_counts[cell] = remaining
	_refresh_craft_result()
	queue_redraw()

func _take_craft_output(craft_all := false):
	# Craft once (or repeatedly while possible on shift-click). Stops when the
	# grid runs out of ingredients or the cursor can't fit another result.
	var before_ids: Array = craft_ids.duplicate()
	var before_counts: Array = craft_counts.duplicate()
	var before_output: int = craft_result_id
	while craft_result_id > 0 and craft_result_count > 0:
		if _is_holding() and (held_block_id != craft_result_id or held_count + craft_result_count > 64):
			break
		var res = player_controller.craft_recipe(
				PackedInt32Array(craft_ids), PackedInt32Array(craft_counts))
		if not (res and res.get("ok", false)):
			break
		var new_counts = res["new_counts"]
		for i in range(4):
			craft_counts[i] = new_counts[i]
			if craft_counts[i] <= 0:
				craft_ids[i] = 0  # drained cell: clear its stale id or matching breaks
		if _is_holding():
			held_count += craft_result_count
		else:
			held_block_id = craft_result_id
			held_count = craft_result_count
		# Re-evaluate the preview against the deducted grid before looping
		_refresh_craft_result()
		if not craft_all:
			break
	queue_redraw()
	# What the craft spent comes apart where it was drawn: the cells it drained,
	# and the preview itself once the recipe is no longer possible.
	for i in range(4):
		if before_counts[i] > 0 and craft_counts[i] <= 0:
			_spend_craft_cell(i, before_ids[i])
	if before_output > 0 and craft_result_id == 0:
		_spend_craft_cell(4, before_output)
