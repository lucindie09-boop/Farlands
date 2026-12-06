extends Node
## Screen Blur's dual-Kawase chain: the five passes around the registry's entry.
##
## The registry's `blur` entry is the chain's last pass. The native overlay
## builds it with the rest of the stack, it carries the two rows the Shaders page
## shows, and it is the pass the saved `blur_enabled` and the N key switch. The
## three downsamples and two earlier upsamples are added here, immediately before
## it in draw order, because a pass chain is not a registry kind: the registry
## describes one rect and one shader per switch, and one switch whose effect
## needs six rects is still one effect. Keeping the entry native is what keeps
## the menu, the saved state and the switch unchanged.
##
## Each pass is a ColorRect with its own BackBufferCopy, the same pair the native
## screen passes use. The copy is what lets the chain stack: every pass samples
## the frame as drawn up to where it sits, so the first downsample sees the frame
## before the blur and the last upsample is the picture the frame ends on. They
## are full-frame passes; a CanvasItem screen texture is the only copy of the
## frame a pass can read and it cannot be sampled into a half-resolution target,
## so the half-resolution pyramid's reach is reproduced in the offsets
## (`blur_scale` 1, 2, 4 on the way down and 4, 2, 1 on the way up) rather than in
## the render targets. The kernels and the reach are the reference dual Kawase's.
##
## The chain is a pure blur: every pass applies its kernel in full, so no
## earlier, narrower level is left as a faint echo under a wider one at a
## high-contrast edge. `blur_amount` is the blur's reach (0 leaves the frame
## untouched, 0.2 is half the reference offset, 1 is five times it); this node's
## job is the strength and the offset reaching every material, and the chain
## showing and hiding with the registry's switch.
##
## It follows that switch and those rows instead of being told about them: the
## native class is the only writer of its own state (the menu, the key and the
## saved settings all go through it), and it has no signal to subscribe to. A
## read of two floats and one bool a frame is the same order of work as the
## overlay's own idle walk, and it keeps the chain in step with every writer
## without a second switch that could disagree.

const BLUR_ID := "blur"
## The passes in front of the registry's blur entry, in draw order: the three
## downsample levels (scales 1, 2, 4) and the two upsamples between the widest
## level and the registry's final one (scales 4, 2). The registry's pass is the
## third upsample (scale 1), which is why the chain is six passes long.
const BLUR_DOWNSAMPLE := preload("res://assets/shaders/blur_downsample.gdshader")
const BLUR_UPSAMPLE := preload("res://assets/shaders/blur.gdshader")
const CHAIN := [
	["blurDown1", BLUR_DOWNSAMPLE, 1.0],
	["blurDown2", BLUR_DOWNSAMPLE, 2.0],
	["blurDown3", BLUR_DOWNSAMPLE, 4.0],
	["blurUp1", BLUR_UPSAMPLE, 4.0],
	["blurUp2", BLUR_UPSAMPLE, 2.0],
]

var _overlay: ShaderOverlay = null
var _rects: Array[ColorRect] = []
var _copies: Array[BackBufferCopy] = []
var _materials: Array[ShaderMaterial] = []
var _last_material: ShaderMaterial = null
var _last_rect: ColorRect = null
var _last_copy: BackBufferCopy = null
var _pass_z := 0
var _built := false
# True so the first sync always applies the switch: the rects and copies are
# created drawing, and a blur that starts off has to be hidden once.
var _on := true
var _amount := -1.0
var _radius := -1.0
# The entry's own state while a screen has borrowed the pass: the menu and the inventory
# set the Screen Blur numbers to their panel's while they are up, and a settings save that
# ran then wrote the panel's numbers into the player's own Screen Blur. What the file has to
# keep is what stood there before the panel, which is what this records.
var _hold_depth := 0
var _held_enabled := false
var _held_amount := 0.0
var _held_radius := 0.0
# What the borrowing screen set the pass to, so its numbers can be told apart from the
# player's, and the switch they pressed while it was up: -1 untouched, 0 off, 1 on.
var _panel_amount := 0.0
var _panel_radius := 0.0
var _player_switch := -1


func _ready() -> void:
	_overlay = get_parent() as ShaderOverlay
	_build()


func _process(_delta: float) -> void:
	if _built:
		_sync()


func _build() -> void:
	if _overlay == null:
		return
	var last := _overlay.get_node_or_null(NodePath(BLUR_ID)) as ColorRect
	var last_copy := _overlay.get_node_or_null(NodePath(BLUR_ID + "BackBuffer")) as BackBufferCopy
	_last_material = last.material as ShaderMaterial if last != null else null
	if last == null or last_copy == null or _last_material == null:
		push_warning("blur_chain: no blur pass to build the chain around")
		return
	_last_rect = last
	_last_copy = last_copy
	_pass_z = last.z_index
	# Everything is inserted immediately before the registry's own copy, so the
	# six passes draw one after the other and the registry's pass stays last.
	var at := last_copy.get_index()
	var slot := 0
	for step in CHAIN:
		var pass_name := String(step[0])
		var copy := BackBufferCopy.new()
		copy.name = pass_name + "BackBuffer"
		copy.copy_mode = BackBufferCopy.COPY_MODE_DISABLED
		copy.z_index = last.z_index
		_overlay.add_child(copy)
		_overlay.move_child(copy, at + slot)
		slot += 1
		var rect := ColorRect.new()
		rect.name = pass_name
		rect.set_anchors_preset(Control.PRESET_FULL_RECT)
		rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
		rect.color = Color(0, 0, 0, 0)
		rect.z_index = last.z_index
		var material := ShaderMaterial.new()
		material.shader = step[1] as Shader
		material.set_shader_parameter("blur_scale", float(step[2]))
		rect.material = material
		_overlay.add_child(rect)
		_overlay.move_child(rect, at + slot)
		slot += 1
		_copies.append(copy)
		_rects.append(rect)
		_materials.append(material)
	# The registry's pass is the chain's last upsample; the pyramid level its
	# shader needs but the registry does not offer as a row is set here.
	_last_material.set_shader_parameter("blur_scale", 1.0)
	_built = true
	_sync()


## Draw the whole chain below the HUD while the screen that asked for it is up:
## the copies then capture the world without the HUD art, and the hotbar, the
## inventory and every other panel stay crisp over the blur. `-1` is the world
## pass's own depth and every blur pass is later in the tree, so the blur still
## draws over the world. Other effects are untouched; this only moves the six
## passes that are the blur.
func set_under_hud(on: bool) -> void:
	if not _built:
		return
	var z := -1 if on else _pass_z
	for i in _rects.size():
		_rects[i].z_index = z
		_copies[i].z_index = z
	_last_rect.z_index = z
	_last_copy.z_index = z


## A screen is about to set the Screen Blur numbers to its panel's: remember the player's
## own first, so a save taken while the panel is up still writes those. Two holders keep the
## first snapshot; the screens restore the values themselves, so this only tracks the truth.
func begin_panel_blur(panel_amount: float, panel_radius: float) -> void:
	if _overlay == null:
		return
	if _hold_depth == 0:
		_held_enabled = _overlay.is_enabled(BLUR_ID)
		_held_amount = float(_overlay.get_value(BLUR_ID, "blur_amount"))
		_held_radius = float(_overlay.get_value(BLUR_ID, "blur_radius"))
		_player_switch = -1
	_panel_amount = panel_amount
	_panel_radius = panel_radius
	_hold_depth += 1


func end_panel_blur() -> void:
	if _hold_depth > 0:
		_hold_depth -= 1


## A press on the Screen Blur switch while a screen holds the pass is the player's own
## choice: the panel's loan must not turn it back on when the screen closes, and the file
## must record the switch as they left it.
func note_player_switch(on: bool) -> void:
	_player_switch = 1 if on else 0


## What the player set, in the registry's own keys: the live entry while nothing is
## borrowing the pass, and while a panel is, its numbers where the player has not replaced
## them - their switch, or a strength they dragged on the Shaders page, wins.
func player_blur_state() -> Dictionary:
	if _overlay == null:
		return {}
	var enabled: bool = _overlay.is_enabled(BLUR_ID)
	var amount := float(_overlay.get_value(BLUR_ID, "blur_amount"))
	var radius := float(_overlay.get_value(BLUR_ID, "blur_radius"))
	if _hold_depth > 0:
		enabled = _held_enabled if _player_switch < 0 else _player_switch == 1
		if is_equal_approx(amount, _panel_amount):
			amount = _held_amount
		if is_equal_approx(radius, _panel_radius):
			radius = _held_radius
	return {"enabled": enabled, "blur_amount": amount, "blur_radius": radius}


func _sync() -> void:
	var on := _overlay.is_enabled(BLUR_ID)
	var amount := float(_overlay.get_value(BLUR_ID, "blur_amount"))
	var radius := float(_overlay.get_value(BLUR_ID, "blur_radius"))
	if on != _on:
		_on = on
		_show(on)
	if not is_equal_approx(amount, _amount) or not is_equal_approx(radius, _radius):
		_amount = amount
		_radius = radius
		_push(amount, radius)


func _push(amount: float, radius: float) -> void:
	for material in _materials:
		material.set_shader_parameter("blur_amount", amount)
		material.set_shader_parameter("blur_radius", radius)
	# The registry's own material is pushed by its `set_value`, but the chain's
	# first sync is the values the entry was built with, which that path never
	# saw; setting them here keeps every pass on the same numbers from frame one.
	_last_material.set_shader_parameter("blur_amount", amount)
	_last_material.set_shader_parameter("blur_radius", radius)


func _show(on: bool) -> void:
	for i in _rects.size():
		_rects[i].visible = on
		var copy := _copies[i]
		copy.visible = on
		# An off chain makes no copy, exactly like an off native pass: it costs
		# nothing and does not stand between an on pass and the one before it.
		copy.copy_mode = BackBufferCopy.COPY_MODE_VIEWPORT if on else BackBufferCopy.COPY_MODE_DISABLED
