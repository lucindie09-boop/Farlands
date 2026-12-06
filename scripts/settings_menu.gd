extends Control

const MUNRO_FONT: Font = preload("res://assets/fonts/munro.ttf")
const BUTTON_TEX: Texture2D = preload("res://assets/textures/gui/button.png")
const BUTTON_SQUARE_TEX: Texture2D = preload("res://assets/textures/gui/button_square.png")
const UNDO_TEX: Texture2D = preload("res://assets/textures/gui/undo_button.png")
const EXPORT_TEX: Texture2D = preload("res://assets/textures/gui/export_button.png")
const IMPORT_TEX: Texture2D = preload("res://assets/textures/gui/import_button.png")
const SETTINGS_TEX: Texture2D = preload("res://assets/textures/gui/settings_button.png")
const SLIDER_TRACK_TEX: Texture2D = preload("res://assets/textures/gui/slider_button.png")
const UIArt := preload("res://scripts/ui_art.gd")
const SLIDER_THUMB_TEX: Texture2D = preload("res://assets/textures/gui/slider.png")
const SETTINGS_PATH := "user://settings.cfg"
# The preview page's switch: unset (the default) builds today's page exactly.
# The variable keeps the rail preview's name so the command that already opened
# that preview still opens one; the page it opens is the card page now.
const PREVIEW_ENV := "FARLANDS_SETTINGS_RAIL"
# The day-horizon variants saved for later; the default is #2652a6. The tooltip
# on the Day Horizon picker lists the variants, so the hex
# values stay with the control that uses them, and a saved settings.cfg still
# wins over the default.
const DAY_HORIZON_VARIANTS := ["ff1212", "1b9131", "1b7b91", "28de0e", "5beac5"]

# -----------------------------------------------------------------------------
# The metrics. Every size the menu draws is one of these, in interface units:
# one unit is _ui_scale() screen pixels, and at GUI scale 2 (what the reference
# interface calls Normal) a standard button is UNIT_BUTTON_W x UNIT_BUTTON_H
# units = 400x40 screen pixels with 16-pixel text. Widgets are 20 units tall and
# text is 8 units tall â€” the same 20/8 the reference layout uses â€” which is what
# the sizes written out at each call site had drifted away from: the buttons were
# drawn at two thirds of that while their labels stayed full size.
# -----------------------------------------------------------------------------
const UNIT_FONT := 8.0            # the interface font's height: EVERY label
const UNIT_BUTTON_W := 200.0      # a full-width button: menu rows and footer actions
const UNIT_BUTTON_H := 20.0       # every widget's height, sliders included
const UNIT_OPTION_W := 150.0      # one option in the two-column list
const UNIT_UNDO_W := 20.0         # a per-row reset: a square icon (== UNIT_BUTTON_H)
const UNIT_HEADING_ICON_W := 10.0 # heading export/import/reset icons: 50% of UNIT_UNDO_W
const UNIT_RESET_W := 60.0        # a small action button (the galleries' CLOSE)
const UNIT_ROW_GAP := 2.0         # between an option and its reset
const UNIT_HEADING_H := 24.0      # a category heading: 10-unit icons, tall enough to give the title 8u of air above it
const UNIT_GAP := 4.0             # between two rows
const UNIT_COL_GAP := 8.0         # between the two columns
const UNIT_MARGIN := 8.0          # around the content box and inside the bars
# The pane takes this much back at each end of the box. The section column moved into
# the page's right margin, so the box no longer has to leave room beside it, and the
# height that frees is better spent on the rows than on two margins.
const UNIT_PANE_GROW := 4.0
const UNIT_BAR_H := 20.0          # the title bar and the action bar
const UNIT_BOX_PAD := 4.0         # inside the content box's border
const UNIT_SCROLLBAR_W := 6.0
# A card row: the name in its own column on the left, the control on the right,
# and a slider's value past the track's right end rather than on top of it.
const UNIT_CARD_LABEL_W := 120.0  # the card row's label column: the longest name it holds
const UNIT_CARD_VALUE_W := 48.0   # a slider's value, beside the track
const UNIT_CARD_BORDER := 1.0     # a card's outline, in units, before the GUI scale

# The soft plate behind every section, on the inventory screen's own three
# numbers (scripts/inventory.gd): the same alpha, the same 10-unit falloff and the
# same 2-unit drop. A section has no opaque panel of its own, so the plate's
# interior is what separates it from the world - see section_shadow.gdshader.
const SECTION_SHADOW_SHADER: Shader = preload("res://assets/shaders/section_shadow.gdshader")
# The pane's own top and bottom edge: a vertical alpha gradient its children are masked
# by, so a row scrolling under an edge dissolves instead of being cut at the box's line.
const UNIT_PANE_FADE := 12.0
const UNIT_SECTION_SHADOW_BLUR := 10.0
const UNIT_SECTION_SHADOW_OFFSET := 2.0
# The plate's own corner, which the inventory's square shadow does not have: the
# halo follows a rounded outline instead of a squared one. In units, so it grows
# with the GUI scale; the shader takes it out of both half extents, so it is also
# the radius the fade is measured around at the corner.
const UNIT_SECTION_SHADOW_CORNER := 6.0
const SECTION_SHADOW_ALPHA := 0.3375
# The air between two sections' plates. One plate's halo reaches 10 units down and
# the next one's 10 up, plus the 2-unit drop, so 24 is 2 units of clear air between
# them: with less, the two halos overlap and the seam between the sections is
# darkened twice.
const UNIT_SECTION_GAP := 24.0

# The reference screen's colours: a slightly lighter box between the bars, and
# headings in the teal it labels its sections with. The dark bars themselves are
# gone â€” the title and footer actions stand directly on the dimmed world.
const BOX_COLOR := Color(0.05, 0.06, 0.08, 0.75)
const BOX_BORDER_COLOR := Color(0.32, 0.35, 0.4, 0.9)
# A card on the preview page is the box's colour with the box's outline: the
# settings page itself stays transparent, so the cards are what makes a surface.
const CARD_COLOR := Color(0.05, 0.06, 0.08, 0.85)
const CARD_DESC_COLOR := Color(0.62, 0.66, 0.72)
const HEADING_COLOR := Color(0.38, 0.85, 0.78)
# A category heading is one step brighter than a group heading: the merged
# settings page uses it for each settings area, exactly like the reference's
# Video Settings marks its groups, but ours sits above its groups.
const CATEGORY_COLOR := Color(0.92, 0.94, 0.97)
# The screen behind the whole menu is the inventory's own treatment, not a flat
# black wash: the world blurred by the screen-blur registry entry, one 35% black
# scrim over it, and the inventory's soft vignette above that, so the two
# full-screen menus read as one family. The numbers are the inventory's
# (scripts/inventory.gd); they are repeated rather than shared because the two
# screens are the same surface at different moments, and a third file they both
# had to import would be a worse coupling than two constants that must agree.
const PANEL_BLUR_ID := "blur"
const PANEL_BLUR_STRENGTH := 0.6
const PANEL_BLUR_OFFSET := 1.4
const PANEL_DIM_ALPHA := 0.35
const PANEL_VIGNETTE_SHADER: Shader = preload("res://assets/shaders/inventory_vignette.gdshader")
const PANEL_VIGNETTE_START := 0.62
const PANEL_VIGNETTE_ALPHA := 0.30
# A row that cannot change anything while an option above it is off is drawn at this
# alpha: dark enough to read as inactive at a glance, light enough to still show the
# value it holds (and will use the moment the option is switched back on).
const DEPENDENT_ALPHA := 0.55

const SCROLL_TRACK_COLOR := Color(0.0, 0.0, 0.0, 0.45)
const SCROLL_GRABBER_COLOR := Color(0.78, 0.8, 0.85, 0.9)
const HINT_COLOR := Color(1.0, 0.7, 0.3)
# A shader page whose shader is off pulses its title between full white and this
# much of it, at this many cycles per second: the rows on that page still write
# to the stack, but nothing on screen changes, and the title is the one thing on
# it that can say so without being a second switch.
const TITLE_PULSE_LOW := 0.35
const TITLE_PULSE_HZ := 0.5

# Actions exposed on the CONTROLS page. The engine keeps the pristine project
# defaults as the per-row reset target; runtime rebinding swaps InputMap events.
const CONTROL_BINDINGS := [
	["move_forward", "Walk Forward"],
	["move_back", "Walk Back"],
	["move_left", "Strafe Left"],
	["move_right", "Strafe Right"],
	["jump", "Jump"],
	["sprint", "Sprint"],
	["sneak", "Sneak"],
	["mouse_click_left", "Break / Attack"],
	["mouse_click_right", "Place / Use"],
	["fly_toggle", "Toggle Flight"],
	["toggle_inventory", "Inventory"],
	["drop_item", "Drop Item (Ctrl: whole stack)"],
	["toggle_chat", "Chat"],
	["toggle_third_person", "Third Person"],
]

@onready var player_controller = get_node("/root/Main/Player")
@onready var chunk_manager = get_node("/root/Main/ChunkManager")
@onready var crosshair_node = get_node_or_null("/root/Main/HUD/Crosshair")
@onready var fps_counter_node = get_node_or_null("/root/Main/HUD/FPSCounter")
@onready var block_outline_node = get_node_or_null("/root/Main/BlockOutline")
@onready var godrays_node = get_node_or_null("/root/Main/HUD/GodRaysOverlay")
@onready var cloud_layer_node = get_node_or_null("/root/Main/CloudLayer")
# The screen-shader stack (data/shaders.json). It owns the shaders' live state;
# this menu is the one that persists it, because this menu owns settings.cfg.
@onready var shader_overlay = get_node_or_null("/root/Main/HUD/ShaderOverlay")

var is_open = false
var _current_page: String = "pause"

var _bg: ColorRect
# The inventory's vignette, drawn over the scrim and under the pages.
var _vignette: ColorRect
# The blur state the menu found on the overlay, put back when it closes: N leaves
# the blur on in the world and the Shaders page can leave its own numbers on that
# row, and closing the menu must overwrite neither.
var _blur_active = false
var _blur_before_enabled = false
var _blur_before_amount = 0.2
var _blur_before_radius = 1.8
var _pages: Dictionary = {}
# The rows of every shader page and of the list they hang off, written to together:
# one stack, so an imported code pulls all of it back in step.
var _shader_syncs: Array = []
# Each shader page's title label, by page name, so the pulse below can reach it.
var _shader_page_titles: Dictionary = {}
# The Sky category's rows, re-read after an imported FAR code changes the sky
# colours out of band: the FAR codec lives on Advanced Rendering.
var _sky_visual_syncs: Array = []
var _title_pulse := 0.0

var _default_gui_scale: float = 2.0
# The ground's sky-light colours, not the sky overhead. The latter are the
# _default_*_zenith values below.
var _default_day_sky: Color = Color(1, 1, 1, 1)
var _default_night_sky: Color = Color(0, 0, 0, 1)
var _default_day_zenith: Color = Color(0.06, 0.20, 0.85, 1.0)
var _default_night_zenith: Color = Color(0.001, 0.004, 0.015, 1.0)
var _default_day_horizon: Color = Color(0.1490196, 0.3215686, 0.6509804, 1.0)
var _default_night_horizon: Color = Color(0.0, 0.0, 0.0, 1.0)
var _default_day_cloud: Color = Color(1.0, 1.0, 1.0, 1.0)
var _default_night_cloud: Color = Color(0.0, 0.0, 0.0, 1.0)
var _default_cloud_layers: int = 3
var _default_cloud_spacing: float = 256.0
var _default_render_distance: int = 32
var _default_lod_distance: int = 0
var _default_lod_detail: float = 0.5
var _default_far_lod_distance: int = 16
var _default_far_lod_detail: float = 0.25
# The seed-grid far mode (docs/lod-modes.md): off by default, and off means no
# tile exists at all, so the reset row restores the world exactly as it was.
var _default_lod_grid_enabled: bool = false
var _default_lod_grid_spacing: int = 32
# How far past the level ladder the far field reaches, in rings of the OUTERMOST
# spacing level. The slider below is in blocks, because that is the distance a
# reader thinks in; the property is in rings, because 256 blocks is what one ring
# is worth at that spacing (a tile there is a single quad).
var _default_lod_grid_outer: int = 0
const FAR_RING_BLOCKS := 256
var _default_contrast: float = 1.0
var _default_saturation: float = 1.0
var _default_ao_color: Color = Color(0, 0, 0, 1)
var _default_ao_strength: float = 1.0
var _default_darkness_color: Color = Color(0, 0, 0, 1)
var _default_smooth_lighting: bool = false
var _default_fog_mode: int = 3  # 0=disabled, 1=edge, 2=linear, 3=exponential
var _default_godrays: bool = true
var _default_godrays_quality: int = 100   # percent of the resolution-derived taps
var _default_mipmaps_enabled: bool = true
var _default_mipmap_bias: float = 0.1
var _default_textures_enabled: bool = true
var _default_compression_enabled: bool = false
var _default_fps_cap: int = 0
var _default_fps_counter_interval: float = 0.25
var _default_msaa_3d: int = 0

var _skin_dark_mode := false
var _skin_bg: ColorRect
var _skin_title: Label
var _skin_hex: Label
var _skin_hint: Label
var _skin_picker: ColorPicker
var _skin_preview: Control
var _skin_toggle: Button
var _skin_uv_toggle: Button
var _skin_undo_btn: Button
var _skin_tool_btn: Button
var _skin_name_edit: LineEdit
var _skin_save_btn: Button
var _skin_load_btn: Button
var _skin_noise_label: Label
var _skin_noise_slider: HSlider
var _skin_noise_value: Label
var _skin_noise := 0.0
var _skin_gallery: Control
var _skin_gallery_grid: GridContainer
var _skin_gallery_timer: Timer
var _skin_gallery_spins: Array = []

var _block_bg: ColorRect
var _block_title: Label
var _block_hex: Label
var _block_hint: Label
var _block_picker: ColorPicker
var _block_preview: Control
var _block_undo_btn: Button
var _block_tool_btn: Button
var _block_name_edit: LineEdit
var _block_save_btn: Button
var _block_load_btn: Button
var _block_dark_toggle: Button
var _block_uv_toggle: Button
var _block_gallery: Control
var _block_gallery_grid: GridContainer
var _block_gallery_timer: Timer
var _block_gallery_spins: Array = []
var _block_tool := "DRAW"
var _block_color := Color.WHITE
var _block_noise_label: Label
var _block_noise_slider: HSlider
var _block_noise_value: Label
var _block_noise := 0.0

var _controls_defaults := {}
var _control_buttons := {}
var _capturing_action := ""
var _controls_hint: Label = null

var _block_outline_defaults := {
	"outline_enabled": true,
	"outline_color": Color.BLACK,
	"outline_thickness": 0.1,
	"outline_opacity": 1.0,
	"outline_pulse_enabled": false,
	"outline_pulse_speed": 2.0,
	"outline_pulse_min_opacity": 0.3,
	"outline_pulse_max_opacity": 1.0,
	"fill_enabled": false,
	"fill_color": Color(0.0, 0.0, 0.0, 1.0),
	"fill_opacity": 0.3,
	"fill_pulse_enabled": false,
	"fill_pulse_speed": 2.0,
	"fill_pulse_min_opacity": 0.1,
	"fill_pulse_max_opacity": 0.5,
	"reach_distance": 5.0,
}

var _crosshair_defaults := {
	"cross_enabled": true,
	"cross_length": 9.0,
	"cross_thickness": 2.0,
	"cross_opacity": 1.0,
	"cross_spacing": 0.0,
	"top_line_enabled": true,
	"cross_color": Color.WHITE,
	"cross_rotation": 0.0,
	"cross_contrast": true,
	"dot_enabled": false,
	"dot_size": 3.0,
	"dot_opacity": 1.0,
	"dot_color": Color.WHITE,
	"dot_rotation": 0.0,
	"dot_contrast": false,
	"cross_dot_collision": true,
}

var _save_timer: Timer = null
var _fps_cap: int = 0
var _fps_counter_interval: float = 0.25

func _ready():
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	# The scrim the world shows through: black at the inventory's own 35%, and the
	# one node that swallows clicks, so nothing behind the menu can be pressed while
	# it is up.
	_bg = ColorRect.new()
	_bg.color = Color(0.0, 0.0, 0.0, PANEL_DIM_ALPHA)
	_bg.set_anchors_preset(Control.PRESET_FULL_RECT)
	_bg.mouse_filter = Control.MOUSE_FILTER_STOP
	add_child(_bg)
	# The same vignette the inventory drops over its scrim, at its own two numbers:
	# a soft darkening of the outer band, so the corners settle without a visible
	# ring. Added before any page, so every page draws over it.
	_vignette = ColorRect.new()
	_vignette.name = "MenuVignette"
	_vignette.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_vignette.set_anchors_preset(Control.PRESET_FULL_RECT)
	var vignette_material := ShaderMaterial.new()
	vignette_material.shader = PANEL_VIGNETTE_SHADER
	vignette_material.set_shader_parameter("vignette_start", PANEL_VIGNETTE_START)
	vignette_material.set_shader_parameter("vignette_alpha", PANEL_VIGNETTE_ALPHA)
	_vignette.material = vignette_material
	add_child(_vignette)
	_default_gui_scale = UIScale.value
	_default_day_sky = chunk_manager.get_day_sky_color()
	_default_night_sky = chunk_manager.get_night_sky_color()
	_default_day_zenith = chunk_manager.get_day_zenith_color()
	_default_night_zenith = chunk_manager.get_night_zenith_color()
	_default_day_horizon = chunk_manager.get_day_horizon_color()
	_default_night_horizon = chunk_manager.get_night_horizon_color()
	_default_day_cloud = cloud_layer_node.day_color if cloud_layer_node else _default_day_cloud
	_default_night_cloud = cloud_layer_node.night_color if cloud_layer_node else _default_night_cloud
	_default_cloud_layers = cloud_layer_node.cloud_layers if cloud_layer_node else _default_cloud_layers
	_default_cloud_spacing = cloud_layer_node.cloud_layer_spacing if cloud_layer_node else _default_cloud_spacing
	_default_render_distance = chunk_manager.get_render_distance()
	_default_lod_distance = chunk_manager.get_lod_distance()
	_default_lod_detail = chunk_manager.get_lod_detail_level()
	_default_far_lod_distance = chunk_manager.get_far_lod_distance()
	_default_far_lod_detail = chunk_manager.get_far_lod_detail_level()
	_default_lod_grid_enabled = chunk_manager.get_lod_grid_enabled()
	_default_lod_grid_spacing = chunk_manager.get_lod_grid_spacing()
	_default_lod_grid_outer = chunk_manager.get_lod_grid_outer_rings()
	_default_contrast = chunk_manager.get_contrast()
	_default_saturation = chunk_manager.get_saturation()
	_default_ao_color = chunk_manager.get_ao_color()
	_default_ao_strength = chunk_manager.get_ao_strength()
	_default_darkness_color = chunk_manager.get_darkness_color()
	_default_smooth_lighting = chunk_manager.get_smooth_lighting()
	# Don't load fog_mode from chunk_manager - keep hardcoded default for reset
	# _default_fog_mode = chunk_manager.get_fog_mode()
	_default_mipmaps_enabled = chunk_manager.get_mipmaps_enabled()
	_default_mipmap_bias = chunk_manager.get_mipmap_bias()
	_default_textures_enabled = chunk_manager.get_textures_enabled()
	_default_compression_enabled = chunk_manager.get_compression_enabled()
	_default_msaa_3d = get_viewport().msaa_3d
	if fps_counter_node:
		_default_fps_counter_interval = fps_counter_node.update_interval
	_fps_counter_interval = _default_fps_counter_interval
	if crosshair_node:
		for k in _crosshair_defaults:
			_crosshair_defaults[k] = crosshair_node.get(k)
	if block_outline_node:
		for k in _block_outline_defaults:
			_block_outline_defaults[k] = block_outline_node.get(k)
	# Snapshot each controls action's pristine project.godot bindings BEFORE any
	# saved overrides are applied, so the page's reset buttons always return to
	# the real defaults no matter what happened this session.
	for cb in CONTROL_BINDINGS:
		_controls_defaults[cb[0]] = InputMap.action_get_events(cb[0]).duplicate()
	_load_settings()
	Engine.max_fps = _fps_cap
	_apply_fps_counter_interval()
	hide()
func _exit_tree():
	_save_settings()

# The FPS readout's repaint period, in seconds. The menu owns the value (it is
# what settings.cfg stores); the node only renders at it, so a slider drag changes
# the cadence on the spot rather than at the next launch.
func _apply_fps_counter_interval() -> void:
	if fps_counter_node:
		fps_counter_node.update_interval = _fps_counter_interval

func _schedule_save():
	if _save_timer == null:
		_save_timer = Timer.new()
		_save_timer.one_shot = true
		_save_timer.timeout.connect(_save_settings)
		add_child(_save_timer)
	_save_timer.start(0.5)

func _save_settings():
	var cfg := ConfigFile.new()
	cfg.set_value("gui", "scale", UIScale.value)
	if cfg.has_section_key("gui", "crosshair"):
		cfg.erase_section_key("gui", "crosshair")
	if cfg.has_section_key("gui", "block_outline"):
		cfg.erase_section_key("gui", "block_outline")
	for k in _crosshair_defaults:
		cfg.set_value("gui", k, crosshair_node.get(k) if crosshair_node else _crosshair_defaults[k])
	for k in _block_outline_defaults:
		cfg.set_value("gui", k, block_outline_node.get(k) if block_outline_node else _block_outline_defaults[k])
	cfg.set_value("lighting", "day_sky_color", chunk_manager.get_day_sky_color())
	cfg.set_value("lighting", "night_sky_color", chunk_manager.get_night_sky_color())
	cfg.set_value("lighting", "day_zenith_color", chunk_manager.get_day_zenith_color())
	cfg.set_value("lighting", "night_zenith_color", chunk_manager.get_night_zenith_color())
	cfg.set_value("lighting", "day_horizon_color", chunk_manager.get_day_horizon_color())
	cfg.set_value("lighting", "night_horizon_color", chunk_manager.get_night_horizon_color())
	cfg.set_value("lighting", "day_cloud_color", _cloud_day_color())
	cfg.set_value("lighting", "night_cloud_color", _cloud_night_color())
	cfg.set_value("lighting", "cloud_layers", _cloud_layers_value())
	cfg.set_value("lighting", "cloud_layer_spacing", _cloud_spacing_value())
	cfg.set_value("lighting", "contrast", chunk_manager.get_contrast())
	cfg.set_value("lighting", "saturation", chunk_manager.get_saturation())
	cfg.set_value("lighting", "ao_color", chunk_manager.get_ao_color())
	cfg.set_value("lighting", "ao_strength", chunk_manager.get_ao_strength())
	cfg.set_value("lighting", "darkness_color", chunk_manager.get_darkness_color())
	cfg.set_value("lighting", "smooth_lighting", chunk_manager.get_smooth_lighting())
	cfg.set_value("render", "distance", chunk_manager.get_render_distance())
	cfg.set_value("render", "lod_distance", chunk_manager.get_lod_distance())
	cfg.set_value("render", "lod_detail_level", chunk_manager.get_lod_detail_level())
	cfg.set_value("render", "far_lod_distance", chunk_manager.get_far_lod_distance())
	cfg.set_value("render", "far_lod_detail_level", chunk_manager.get_far_lod_detail_level())
	cfg.set_value("render", "lod_grid_enabled", chunk_manager.get_lod_grid_enabled())
	cfg.set_value("render", "lod_grid_spacing", chunk_manager.get_lod_grid_spacing())
	cfg.set_value("render", "lod_grid_outer_rings", chunk_manager.get_lod_grid_outer_rings())
	cfg.set_value("render", "fog_mode", chunk_manager.get_fog_mode())
	cfg.set_value("render", "godrays", godrays_node.visible if godrays_node else _default_godrays)
	cfg.set_value("render", "godrays_quality", godrays_node.quality if godrays_node else _default_godrays_quality)
	cfg.set_value("render", "mipmaps_enabled", chunk_manager.get_mipmaps_enabled())
	cfg.set_value("render", "mipmap_bias", chunk_manager.get_mipmap_bias())
	cfg.set_value("render", "textures_enabled", chunk_manager.get_textures_enabled())
	cfg.set_value("render", "compression_enabled", chunk_manager.get_compression_enabled())
	cfg.set_value("render", "fps_cap", _fps_cap)
	cfg.set_value("render", "fps_counter_interval", _fps_counter_interval)
	cfg.set_value("render", "msaa_3d", get_viewport().msaa_3d)
	cfg.set_value("gui", "skin_dark_mode", _skin_dark_mode)
	cfg.set_value("gui", "skin_noise", _skin_noise)
	cfg.set_value("gui", "block_noise", _block_noise)
	# A shader's state is its switch plus one value per uniform, keyed by the
	# shader's id and the uniform's name (see data/shaders.json). Screen Blur is the one
	# entry a screen borrows for its own backdrop, so the file records the player's state
	# rather than the panel's while one is up (see blur_chain.player_blur_state).
	var blur_state := {}
	if shader_overlay:
		var chain := shader_overlay.get_node_or_null(NodePath("BlurChain"))
		if chain != null:
			blur_state = chain.call("player_blur_state")
		for definition in shader_overlay.get_definitions():
			var id := String(definition.get("id", ""))
			var held: Dictionary = blur_state if id == PANEL_BLUR_ID else {}
			cfg.set_value("shaders", id + "_enabled",
				held.get("enabled", shader_overlay.is_enabled(id)))
			for param in definition.get("params", []):
				var key := String(param.get("key", ""))
				cfg.set_value("shaders", id + "_" + key,
					held.get(key, shader_overlay.get_value(id, key)))
	for cb in CONTROL_BINDINGS:
		cfg.set_value("controls", cb[0], _serialize_action_events(cb[0]))
	cfg.save(SETTINGS_PATH)

func _load_settings():
	if not FileAccess.file_exists(SETTINGS_PATH):
		return
	var cfg := ConfigFile.new()
	if cfg.load(SETTINGS_PATH) != OK:
		return
	# The day's length used to be a setting here and nothing reads it now. _save_settings
	# would drop the leftover whenever it next ran; this drops it at the next launch
	# instead, saving the loaded file minus that one key.
	if cfg.has_section_key("lighting", "day_duration"):
		cfg.erase_section_key("lighting", "day_duration")
		cfg.save(SETTINGS_PATH)
	UIScale.set_scale(clampf(cfg.get_value("gui", "scale", UIScale.value), 1.0, 4.0))
	for k in _crosshair_defaults:
		if crosshair_node:
			crosshair_node.set(k, cfg.get_value("gui", k, _crosshair_defaults[k]))
	for k in _block_outline_defaults:
		if block_outline_node:
			block_outline_node.set(k, cfg.get_value("gui", k, _block_outline_defaults[k]))
	chunk_manager.set_day_sky_color(cfg.get_value("lighting", "day_sky_color", chunk_manager.get_day_sky_color()))
	chunk_manager.set_night_sky_color(cfg.get_value("lighting", "night_sky_color", chunk_manager.get_night_sky_color()))
	chunk_manager.set_day_zenith_color(cfg.get_value("lighting", "day_zenith_color", chunk_manager.get_day_zenith_color()))
	chunk_manager.set_night_zenith_color(cfg.get_value("lighting", "night_zenith_color", chunk_manager.get_night_zenith_color()))
	chunk_manager.set_day_horizon_color(cfg.get_value("lighting", "day_horizon_color", chunk_manager.get_day_horizon_color()))
	chunk_manager.set_night_horizon_color(cfg.get_value("lighting", "night_horizon_color", chunk_manager.get_night_horizon_color()))
	_set_cloud_day_color(cfg.get_value("lighting", "day_cloud_color", _cloud_day_color()))
	_set_cloud_night_color(cfg.get_value("lighting", "night_cloud_color", _cloud_night_color()))
	_set_cloud_layers(cfg.get_value("lighting", "cloud_layers", _cloud_layers_value()))
	_set_cloud_layer_spacing(cfg.get_value("lighting", "cloud_layer_spacing", _cloud_spacing_value()))
	chunk_manager.set_contrast(cfg.get_value("lighting", "contrast", chunk_manager.get_contrast()))
	chunk_manager.set_saturation(cfg.get_value("lighting", "saturation", chunk_manager.get_saturation()))
	chunk_manager.set_ao_color(cfg.get_value("lighting", "ao_color", chunk_manager.get_ao_color()))
	chunk_manager.set_ao_strength(cfg.get_value("lighting", "ao_strength", chunk_manager.get_ao_strength()))
	chunk_manager.set_darkness_color(cfg.get_value("lighting", "darkness_color", chunk_manager.get_darkness_color()))
	chunk_manager.set_smooth_lighting(cfg.get_value("lighting", "smooth_lighting", chunk_manager.get_smooth_lighting()))
	chunk_manager.set_render_distance(int(cfg.get_value("render", "distance", chunk_manager.get_render_distance())))
	chunk_manager.set_lod_distance(int(cfg.get_value("render", "lod_distance", chunk_manager.get_lod_distance())))
	chunk_manager.set_lod_detail_level(cfg.get_value("render", "lod_detail_level", chunk_manager.get_lod_detail_level()))
	chunk_manager.set_far_lod_distance(int(cfg.get_value("render", "far_lod_distance", chunk_manager.get_far_lod_distance())))
	chunk_manager.set_far_lod_detail_level(cfg.get_value("render", "far_lod_detail_level", chunk_manager.get_far_lod_detail_level()))
	chunk_manager.set_lod_grid_spacing(int(cfg.get_value("render", "lod_grid_spacing", chunk_manager.get_lod_grid_spacing())))
	chunk_manager.set_lod_grid_outer_rings(int(cfg.get_value("render", "lod_grid_outer_rings", chunk_manager.get_lod_grid_outer_rings())))
	# Enabled last, so the mode never comes up sampling a configuration the rest of
	# the load has not applied yet.
	chunk_manager.set_lod_grid_enabled(bool(cfg.get_value("render", "lod_grid_enabled", chunk_manager.get_lod_grid_enabled())))
	chunk_manager.set_fog_mode(int(cfg.get_value("render", "fog_mode", chunk_manager.get_fog_mode())))
	if godrays_node:
		godrays_node.visible = cfg.get_value("render", "godrays", _default_godrays)
		godrays_node.quality = clampi(int(cfg.get_value("render", "godrays_quality", _default_godrays_quality)), 25, 200)
	chunk_manager.set_mipmaps_enabled(cfg.get_value("render", "mipmaps_enabled", chunk_manager.get_mipmaps_enabled()))
	chunk_manager.set_mipmap_bias(cfg.get_value("render", "mipmap_bias", chunk_manager.get_mipmap_bias()))
	chunk_manager.set_textures_enabled(cfg.get_value("render", "textures_enabled", chunk_manager.get_textures_enabled()))
	chunk_manager.set_compression_enabled(cfg.get_value("render", "compression_enabled", chunk_manager.get_compression_enabled()))
	var loaded_fps_cap = cfg.get_value("render", "fps_cap", _default_fps_cap)
	_fps_cap = loaded_fps_cap if loaded_fps_cap != 60 else _default_fps_cap
	Engine.max_fps = _fps_cap
	_fps_counter_interval = clampf(float(cfg.get_value("render", "fps_counter_interval",
		_default_fps_counter_interval)), 0.05, 2.0)
	_apply_fps_counter_interval()
	get_viewport().msaa_3d = int(cfg.get_value("render", "msaa_3d", _default_msaa_3d)) as Viewport.MSAA
	_skin_dark_mode = cfg.get_value("gui", "skin_dark_mode", _skin_dark_mode)
	_skin_noise = float(cfg.get_value("gui", "skin_noise", _skin_noise))
	_block_noise = float(cfg.get_value("gui", "block_noise", _block_noise))
	if shader_overlay:
		for definition in shader_overlay.get_definitions():
			var id := String(definition.get("id", ""))
			shader_overlay.set_enabled(id, bool(cfg.get_value("shaders", id + "_enabled",
				bool(definition.get("enabled", false)))))
			for param in definition.get("params", []):
				var key := String(param.get("key", ""))
				var fallback: Variant = param.get("default", 0.0)
				var saved: Variant = cfg.get_value("shaders", id + "_" + key, fallback)
				# Two statements rather than a ternary: the two arms are a bool and a
				# float, and a ternary whose arms do not share a type is a warning from
				# the engine's own analyser.
				if String(param.get("type", "float")) == "bool":
					shader_overlay.set_value(id, key, bool(saved))
				else:
					shader_overlay.set_value(id, key, float(saved))
	for cb in CONTROL_BINDINGS:
		var saved: Array = cfg.get_value("controls", cb[0], [])
		if not saved.is_empty():
			_apply_action_events(cb[0], saved)

# The menu draws at the interface's own scale: one unit is one GUI-scale pixel,
# exactly like the rest of the HUD and exactly like the reference at the same
# setting. It used to run at 2/3 of it to "preserve its default look", which is
# what made the same size text sit in visibly smaller buttons than the reference.
func _ui_scale() -> float:
	return UIScale.value

# Every open drops the pages and each one is built when it is first shown. The
# rows read the world and the managers live, so a page kept across opens is a page
# showing the values from before; but building all of them at once was 858
# controls and ~90 ms on the key that opened the menu, for the two pages the
# player was about to look at. Escape now builds its own page and nothing else.
func _invalidate_pages():
	for p in _pages.values():
		if is_instance_valid(p):
			p.queue_free()
	_pages.clear()
	_sky_visual_syncs.clear()
	_shader_page_titles.clear()
	_shader_syncs = []

## Builds the page `page_name` names unless it is already there. An unknown name
## builds nothing: `_show_page` then has no page to show, which is how a dead row
## shows up rather than a missing one.
func _build_page(page_name: String) -> void:
	if _pages.has(page_name):
		return
	if page_name.begins_with("shader_"):
		_build_shader_pages()
		return
	match page_name:
		"pause": _add_page("pause", _build_pause_page())
		# One settings page for the general categories; controls is its own page.
		"settings": _add_page("settings", _build_settings_page())
		"controls": _add_page("controls", _build_controls_page())
		"shaders": _build_shader_pages()
		"tools": _add_page("tools", _build_tools_page())
		"skin_maker": _add_page("skin_maker", _build_skin_maker_page())
		"block_maker": _add_page("block_maker", _build_block_maker_page())

# The Shaders page is a list of shaders; each of them gets a page of its own for
# its uniforms, so one shader with a dozen knobs cannot bury the next one. They
# are built together and share one `syncs` list with the list page because the
# codec on that page's heading covers the whole stack: importing a code has to
# pull every row on every one of them back in step, not only the rows on the page
# the code was pasted into. So a shader page is never built without the rest.
func _build_shader_pages() -> void:
	if _pages.has("shaders"):
		return
	_add_page("shaders", _build_shaders_page(_shader_syncs))
	for definition in _shader_definitions():
		_add_page("shader_" + String(definition.get("id", "")),
			_build_shader_page(definition, _shader_syncs))

## A page enters the menu hidden: `_show_page` is what shows one.
func _add_page(page_name: String, page: Control) -> void:
	_pages[page_name] = page
	page.hide()
	add_child(page)

func _show_page(page_name: String):
	_build_page(page_name)
	_current_page = page_name
	for k in _pages:
		_pages[k].visible = (k == page_name)
	# The skin page was freshly rebuilt on open, so the preview node only exists
	# once it enters the tree. Re-apply any stored noise against the manager's
	# reversibility base now that it does; with an identical value it's a no-op.
	if page_name == "skin_maker" and _skin_preview != null && is_instance_valid(_skin_preview):
		_skin_preview.set_noise(_skin_noise)
	# The block page preview needs color/tool sync on open
	if page_name == "block_maker" and _block_preview != null && is_instance_valid(_block_preview):
		_block_preview.set_color(_block_color)
		_block_preview.set_tool(_block_tool)
		# Re-apply any stored noise against the manager's reversibility base now
		# that the preview exists; with an identical value it's a no-op.
		if _block_preview.has_method("set_noise"):
			_block_preview.set_noise(_block_noise)

# The pause menu is the reference's in-game menu: its buttons stand on their own
# over the dimmed world. Nothing here is a page of settings, so none of the
# settings chrome belongs on it â€” no title band, no content box, no footer.
func _build_pause_page() -> Control:
	var u := _ui_scale()
	var page := Control.new()
	page.set_anchors_preset(Control.PRESET_FULL_RECT)
	page.mouse_filter = Control.MOUSE_FILTER_IGNORE

	# Resume, then the pages: Settings and Shaders are how the game looks and
	# behaves, Controls and Tools are how it is driven and what it is built with.
	var entries: Array = [
		["Resume", _close],
		["Settings", func(): _show_page("settings")],
		["Shaders", func(): _show_page("shaders")],
		["Controls", func(): _show_page("controls")],
		["Tools", func(): _show_page("tools")],
	]

	var column := VBoxContainer.new()
	# The column is exactly as tall as the buttons it holds, so adding a page is
	# one more entry above and nothing else.
	var col_w := UNIT_BUTTON_W * u
	var col_h := (UNIT_BUTTON_H * float(entries.size()) \
		+ UNIT_GAP * float(entries.size() - 1)) * u
	column.anchor_left = 0.5
	column.anchor_right = 0.5
	column.anchor_top = 0.5
	column.anchor_bottom = 0.5
	column.offset_left = -col_w * 0.5
	column.offset_right = col_w * 0.5
	column.offset_top = -col_h * 0.5
	column.offset_bottom = col_h * 0.5
	column.add_theme_constant_override("separation", int(UNIT_GAP * u))
	column.mouse_filter = Control.MOUSE_FILTER_IGNORE

	for entry in entries:
		var btn := _make_widget_button(String(entry[0]))
		btn.pressed.connect(entry[1])
		column.add_child(btn)
	page.add_child(column)
	return page

# The six areas of the settings page, in the page's order, each as the one
# category section the merged page builds for it, with the line the card page
# shows under its name. Both shapes take the areas from here, so a card and the
# page's own category heading cannot disagree about what an area holds.
func _settings_areas() -> Array:
	var sections: Array = []
	sections.append_array(_category("General", _build_general_sections(),
		"Interface scale and performance."))
	sections.append_array(_category("Block Outline", _build_block_outline_sections(),
		"The box drawn on the block you aim at."))
	sections.append_array(_category("Crosshair", _build_crosshair_sections(),
		"The screen's cross, its dot and its lines."))
	sections.append_array(_category("Sky", _build_sky_sections(),
		"The sky's colours, its clouds and the god rays."))
	# Render before Advanced Rendering: the detail ladder and the far field moved onto
	# the lighting area, and an area that holds the most far-reaching settings is the
	# one the page should end on.
	sections.append_array(_category("Render", _build_render_sections(),
		"Fog, antialiasing, mipmaps and texture options."))
	sections.append_array(_category("Advanced Rendering", _build_lighting_sections(),
		"Ground light, ambient occlusion, image tone and the level-of-detail ladder."))
	return sections

# Escape opens straight into the settings: the general options sit on this one
# scrolling page under their category titles. Controls and Tools each have
# their own page, reached from their own buttons on the pause menu.
#
# FARLANDS_SETTINGS_RAIL=1 (or `-- --settings-cards`, or the rail preview's own
# `-- --settings-rail`) opens the card page instead: one bordered card per area,
# its name with a line saying what it holds, and a single column of rows whose
# label and value stand apart from the control. That row shape is the one
# docs/settings-menu.md's evidence asks for -- the label on the track put a
# slider's thumb through its own value. Every row, reset and code is this page's
# own, so what can be judged is the shape; unset, and this page is exactly as it
# was.
func _build_settings_page() -> Control:
	if _preview_page():
		return _build_card_settings_page()
	return _build_scrolling_page("Settings", _settings_areas(),
		[["Back", func(): _show_page("pause")], ["Done", _close]], UNIT_OPTION_W,
		2, Color(0, 0, 0, 0), false, true)

# Either the environment's switch or a launch argument (an argument is what a
# run from the editor can pass without a shell).
func _preview_page() -> bool:
	var args := OS.get_cmdline_user_args()
	return OS.get_environment(PREVIEW_ENV) == "1" \
		or args.has("--settings-cards") or args.has("--settings-rail")

# The card page: the same six areas, one card each, one column of rows.
func _build_card_settings_page() -> Control:
	return _build_scrolling_page("Settings", _settings_areas(),
		[["Back", func(): _show_page("pause")], ["Done", _close]], UNIT_OPTION_W,
		1, Color(0, 0, 0, 0), true, true)

# Tools is its own page on the pause menu: the two editors and the texture lab are
# not settings, so they are not on the settings list.
func _build_tools_page() -> Control:
	var skin_btn := _make_widget_button("Skin Maker")
	skin_btn.pressed.connect(func(): _show_page("skin_maker"))
	var block_btn := _make_widget_button("Block Maker")
	block_btn.pressed.connect(func(): _show_page("block_maker"))
	var lab_btn := _make_widget_button("Liquid Texture Lab")
	lab_btn.pressed.connect(_open_liquid_lab)
	var goblin_btn := _make_widget_button("Spawn Goblin")
	goblin_btn.pressed.connect(_spawn_mob.bind("goblin"))
	var zombie_btn := _make_widget_button("Spawn Zombie")
	zombie_btn.pressed.connect(_spawn_mob.bind("zombie"))
	return _build_scrolling_page("Tools",
		[["", [["", skin_btn, null], ["", block_btn, null], ["", lab_btn, null],
			["", goblin_btn, null], ["", zombie_btn, null]]]],
		[["Back", func(): _show_page("pause")], ["Done", _close]], UNIT_BUTTON_W, 1,
		Color(0, 0, 0, 0))

# The lab is not a page of this menu: it is its own overlay, which ToolLoader makes
# on first use. So the menu closes first (the lab takes the mouse for its panel when
# it opens) and the loader is asked for it by name.
## A mob appears on whatever block the crosshair was on, so it is placed by the tool
## rather than by this page's own state: the menu closes first (the world is what the
## button is about), then the loader's tool is asked to spawn the mob the button named.
## The tool is the same one for every mob -- what differs is the name handed to it.
func _spawn_mob(mob: String) -> void:
	var loader := get_node_or_null("/root/ToolLoader")
	if loader == null:
		return
	_close()
	var tool: Node = loader.open_tool("goblin")
	if tool != null:
		tool.call("spawn", mob)

func _open_liquid_lab() -> void:
	var loader := get_node_or_null("/root/ToolLoader")
	if loader == null:
		return
	_close()
	loader.open_tool("liquid_lab")

# Shaders is its own page, entered from the pause menu: a screen shader is not a
# property of the world. Its rows come from data/shaders.json, so a new shader is
# a new entry there and nothing here: one row per shader, and that row is the
# switch plus the button that opens the page the shader's own uniforms live on.
# The uniforms are not on this page because one shader with a dozen knobs per
# entry buries the next shader below the fold; the switch stays here because
# flipping the whole stack is a different job from tuning one member of it.
#
# The rows are grouped by the *kind* of effect, one category per kind, in the
# order the registry lists the kinds and under the name it gives each one - and a
# kind with nothing in it is not shown at all, which is what makes the next kind a
# shader and a registry entry rather than a page of code here. Two effects that
# are two different kinds of thing should not read as one list: one of them is a
# picture laid over the frame and the other is the world's own geometry, and a
# player looking for the switch that curves the ground should not have to find it
# under a CRT's heading.
#
# Every row's setter writes through to `shader_overlay` as it is dragged, so a
# slider's effect is on screen while it is being dragged, and `syncs` collects
# one callable per row that re-reads the shader's state: an imported code sets
# the state out of band, and the rows have to be pulled back in step with it. One
# list is shared with the per-shader pages, which is exactly why it is a list.
func _build_shaders_page(syncs: Array) -> Control:
	var u := _ui_scale()
	# The import/export icons and their status line belong to the whole stack
	# rather than to one category of it: the code carries every shader, so the
	# icons ride on the first category that has any rows and the status line stays
	# at the bottom of the page, below all of them.
	var hint := _make_hint_label(u)
	var codec_moved := false
	var sections: Array = []
	for kind in _shader_kinds():
		var rows := _build_shader_rows(syncs, String(kind.get("kind", "")))
		if rows.is_empty():
			continue
		var codec := _shader_codec(syncs, hint) if not codec_moved else {}
		codec_moved = true
		sections.append_array(_category(_shader_kind_name(kind), [["", rows, codec]]))
	if not codec_moved:
		# No shader at all in the registry: the page still has to exist, and its
		# code is the empty stack's.
		sections.append_array(_category("Shader Effects", [["", [], _shader_codec(syncs, hint)]]))
	sections.append(["", [["", hint, null, "span"]]])

	return _build_scrolling_page("Shaders", sections,
		[["Back", func(): _show_page("pause")], ["Done", _close]], UNIT_OPTION_W,
		2, Color(0, 0, 0, 0))

# The kinds the page groups by, in the registry's own order. A registry that
# forgot to declare them still gets a page: the fallback is the definitions
# themselves, grouped by their own `kind` in the order they appear, with the kind
# itself as the heading - every shader reachable, rather than one heading with
# most of its rows missing from it.
func _shader_kinds() -> Array:
	var kinds: Array = shader_overlay.get_kinds() if shader_overlay else []
	if not kinds.is_empty():
		return kinds
	var seen: Array = []
	for definition in _shader_definitions():
		var id := String(definition.get("kind", "screen"))
		if not seen.has(id):
			seen.append({"kind": id, "name": id})
	return seen

# What a kind's category is called: the registry's name for it, or the kind
# itself if it has none, which is all a registry that forgets one deserves.
func _shader_kind_name(kind: Dictionary) -> String:
	var id := String(kind.get("kind", ""))
	return String(kind.get("name", id)) if kind.has("name") else id

# One shader's own page: one row per uniform in registry order, and nothing
# else. In particular no switch of its own - that would be the same switch twice,
# one page apart. Turning the shader on is the list's job, where the row says
# whether it is on; this page is the fine adjustment under it.
func _build_shader_page(definition: Dictionary, syncs: Array) -> Control:
	var rows: Array = _build_shader_param_rows(definition, syncs)
	var id := String(definition.get("id", ""))
	var page := _build_scrolling_page(String(definition.get("name", id)),
		[["", rows]], [["Back", func(): _show_page("shaders")], ["Done", _close]],
		UNIT_OPTION_W, 2, Color(0, 0, 0, 0))
	# Kept by page name so _process can reach it: this page's rows write to a
	# shader that may be switched off, and the title is what says so.
	var title := _page_title(page)
	if title != null:
		_shader_page_titles["shader_" + id] = title
	return page

func _shader_definitions() -> Array:
	return shader_overlay.get_definitions() if shader_overlay else []

# One shader's switch, as the option of a row: the row gives it its label, so it
# reads "CRT Screen: Off". Returns it with the callable that puts it back to the
# state the registry starts it in, which is what that row's undo icon runs.
func _shader_switch(definition: Dictionary, syncs: Array, width: float) -> Array:
	var id := String(definition.get("id", ""))
	var start: bool = bool(definition.get("enabled", false))
	var btn := Button.new()
	_row_value(btn, "On" if shader_overlay.is_enabled(id) else "Off")
	_style_button(btn, width)
	# `apply` and not `show`: a local by that name shadows a method of the class
	# this node extends, which the engine warns about at load.
	var apply := func(on: bool) -> void:
		shader_overlay.set_enabled(id, on)
		_row_value(btn, "On" if on else "Off")
		_note_panel_blur_switch(id, on)
	btn.pressed.connect(func():
		apply.call(not shader_overlay.is_enabled(id))
		_schedule_save())
	syncs.append(func(): _row_value(btn, "On" if shader_overlay.is_enabled(id) else "Off"))
	return [btn, func():
		apply.call(start)
		_schedule_save()]

# The one switch a screen borrows for its own backdrop: a press on it while the menu is
# open is the player's, and closing the menu must not turn the pass back on over it (see
# blur_chain.gd's note_player_switch).
func _note_panel_blur_switch(id: String, on: bool) -> void:
	if id != PANEL_BLUR_ID or not _blur_active or shader_overlay == null:
		return
	var chain := shader_overlay.get_node_or_null(NodePath("BlurChain"))
	if chain != null:
		chain.call("note_player_switch", on)


# One category's rows: one per shader of that kind, its label the shader's own
# name and its option the switch with the button that opens that shader's own page
# beside it, so a whole category can be flipped on and off without scrolling
# through fourteen uniform rows to find the one that turns it off.
func _build_shader_rows(syncs: Array, kind: String) -> Array:
	var u := _ui_scale()
	var rows: Array = []
	for definition in _shader_definitions():
		if String(definition.get("kind", "screen")) != kind:
			continue
		var id := String(definition.get("id", ""))
		# `label` and not `name`: `name` is a property of every Node, so a local by
		# that name shadows it and the engine warns about it at load.
		var label := String(definition.get("name", id))
		# The switch and the settings icon share the option column, so the switch
		# gives the icon its square and the gap beside it up.
		var option := _shader_switch(definition, syncs,
			UNIT_OPTION_W - UNIT_ROW_GAP - UNIT_UNDO_W)
		var settings_btn := _make_icon_button(SETTINGS_TEX)
		settings_btn.tooltip_text = "%s settings" % label
		settings_btn.pressed.connect(func(): _show_page("shader_" + id))
		var pair := HBoxContainer.new()
		pair.add_theme_constant_override("separation", int(UNIT_ROW_GAP * u))
		pair.mouse_filter = Control.MOUSE_FILTER_IGNORE
		pair.add_child(option[0])
		pair.add_child(settings_btn)
		rows.append([label, pair, option[1], "pair"])
	return rows

# The whole stack's export/import code, as a category's codec: the icons the
# heading draws from it act on every shader there is, not on the category they
# happen to sit on, and `refresh` is what pulls every row of every page back in
# step after an imported code sets the state out of band.
func _shader_codec(syncs: Array, hint: Label) -> Dictionary:
	return {
		"export": _export_shaders_code,
		"import": _import_shaders_code,
		"refresh": func():
			for sync in syncs:
				sync.call(),
		"hint": hint,
	}

# One shader's uniforms, in the order the registry lists them.
func _build_shader_param_rows(definition: Dictionary, syncs: Array) -> Array:
	var id := String(definition.get("id", ""))
	var rows: Array = []
	for param in definition.get("params", []):
		var key := String(param.get("key", ""))
		if key == "" or not shader_overlay:
			continue
		var label := String(param.get("label", key))
		var fallback: Variant = param.get("default", 0.0)

		if String(param.get("type", "float")) == "bool":
			var btn := Button.new()
			_row_value(btn, "On" if bool(shader_overlay.get_value(id, key)) else "Off")
			_style_button(btn, 180.0)
			var set_bool := func(value: bool) -> void:
				shader_overlay.set_value(id, key, value)
				_row_value(btn, "On" if value else "Off")
			btn.pressed.connect(func():
				set_bool.call(not bool(shader_overlay.get_value(id, key)))
				_schedule_save())
			rows.append([label, btn, func():
				set_bool.call(bool(fallback))
				_schedule_save()])
			syncs.append(func(): set_bool.call(bool(shader_overlay.get_value(id, key))))
			continue

		var ctrl := _make_slider(float(shader_overlay.get_value(id, key)),
			float(param.get("min", 0.0)), float(param.get("max", 1.0)),
			float(param.get("step", 0.01)),
			func(v: float):
				shader_overlay.set_value(id, key, v)
				_schedule_save(), String(param.get("suffix", "")))
		var set_float := func(value: float) -> void:
			ctrl.get_meta("slider").value = value
			shader_overlay.set_value(id, key, value)
		rows.append([label, ctrl, func():
			set_float.call(float(fallback))
			_schedule_save()])
		syncs.append(func(): set_float.call(float(shader_overlay.get_value(id, key))))
	return rows

# Flatten an area's sections into one category heading followed by its rows. A
# section whose third element is a Dictionary instead of "category" carries that
# area's export/import codec: it contributes no rows of its own, it only hands
# the codec to the heading's icons.
func _category(title: String, grouped: Array, blurb := "") -> Array:
	var rows: Array = []
	var codec := {}
	for section in grouped:
		if section.size() > 2 and section[2] is Dictionary:
			codec = section[2]
		rows.append_array(section[1])
	# The fifth element is the line the card page prints under the area's name: a
	# section that does not carry one simply has no card under its heading.
	return [[title, rows, "category", codec, blurb]]

# Zip two row lists into one grid's worth of rows so the first list reads as
# the left column and the second as the right: the grid fills row-major, so
# head-to-tail would alternate them instead.
func _interleave(left: Array, right: Array) -> Array:
	var rows: Array = []
	for i in range(maxi(left.size(), right.size())):
		if i < left.size():
			rows.append(left[i])
		if i < right.size():
			rows.append(right[i])
	return rows

# Controls has its own page, entered from the pause menu: one row per rebindable
# action, the conflict hint at the end, Reset All below the rows it resets.
func _build_controls_page() -> Control:
	var sections: Array = []
	sections.append_array(_category("Controls", _build_controls_sections()))
	return _build_scrolling_page("Controls", sections,
		[["Back", func(): _show_page("pause")], ["Done", _close]], UNIT_OPTION_W + 20.0,
		2, Color(0, 0, 0, 0))

func _build_general_sections() -> Array:
	var u := _ui_scale()
	# Status hint for import/export feedback, as the last row of the list.
	var hint := _make_hint_label(u)

	var scale_btn := _make_widget_button("", 180.0)
	var scale_values := [1.0, 2.0, 3.0, 4.0]
	_row_value(scale_btn, str(int(round(UIScale.value))) + "x")
	scale_btn.pressed.connect(func():
		var i := scale_values.find(float(int(round(UIScale.value))))
		i = (i + 1) % scale_values.size()
		UIScale.set_scale(scale_values[i])
		_row_value(scale_btn, str(int(scale_values[i])) + "x")
		_schedule_save())
	var reset := func():
		UIScale.set_scale(_default_gui_scale)
		_row_value(scale_btn, str(int(round(_default_gui_scale))) + "x")

	var rd := _make_slider(chunk_manager.get_render_distance(), 2.0, 64.0, 1.0,
		func(v: float):
			chunk_manager.set_render_distance(int(v))
			_schedule_save(), " chunks")
	var rd_reset := func():
		rd.get_meta("slider").value = _default_render_distance
		chunk_manager.set_render_distance(_default_render_distance)
		_schedule_save()

	var fps_cap := _make_slider(float(_fps_cap), 0.0, 300.0, 1.0,
		func(v: float):
			_fps_cap = int(v)
			Engine.max_fps = _fps_cap
			_schedule_save(), " FPS")
	var fps_cap_reset := func():
		fps_cap.get_meta("slider").value = _default_fps_cap
		_fps_cap = _default_fps_cap
		Engine.max_fps = _default_fps_cap
		_schedule_save()

	# How often the readout repaints: short intervals show a burst of frames, long
	# ones average over it, and the counter counts frames itself so the number
	# matches the interval rather than the engine's rolling average.
	var counter_interval := _make_slider(_fps_counter_interval, 0.05, 2.0, 0.05,
		func(v: float):
			_fps_counter_interval = v
			_apply_fps_counter_interval()
			_schedule_save(), " s")
	var counter_interval_reset := func():
		counter_interval.get_meta("slider").value = _default_fps_counter_interval
		_fps_counter_interval = _default_fps_counter_interval
		_apply_fps_counter_interval()
		_schedule_save()

	var codec := {
		"export": _export_general_code,
		"import": _import_general_code,
		"refresh": func():
			_row_value(scale_btn, str(int(round(UIScale.value))) + "x")
			rd.get_meta("slider").value = float(chunk_manager.get_render_distance())
			fps_cap.get_meta("slider").value = float(_fps_cap),
		"hint": hint,
	}

	return [
		["Interface", [
			["GUI Scale", scale_btn, reset],
		]],
		["Performance", [
			["Render Distance", rd, rd_reset],
			["FPS Cap", fps_cap, fps_cap_reset],
			["FPS Counter Update Interval", counter_interval, counter_interval_reset],
		]],
		["", [], codec],
		["", [["", hint, null, "span"]]],
	]

func _build_crosshair_sections() -> Array:
	var u := _ui_scale()
	# A live preview spanning the content column, above the options. It draws
	# from its own `size`, so a container has to be told how big it is.
	var preview: Control = (preload("res://scripts/crosshair_preview.gd") as GDScript).new()
	preview.custom_minimum_size = Vector2(140.0, 120.0) * u
	preview.mouse_filter = Control.MOUSE_FILTER_IGNORE

	# Status hint for import/export feedback, as the last row of the list.
	var crosshair_hint := _make_hint_label(u)

	var controls := {}
	controls["cross_enabled"] = _make_toggle("cross_enabled", _crosshair_val("cross_enabled"))
	controls["cross_color"] = _make_color("cross_color", _crosshair_val("cross_color"))
	controls["cross_length"] = _make_spin(_crosshair_val("cross_length"), 0.0, 40.0, 1.0, "cross_length")
	controls["cross_thickness"] = _make_spin(_crosshair_val("cross_thickness"), 0.0, 10.0, 0.5, "cross_thickness")
	controls["cross_opacity"] = _make_spin(_crosshair_val("cross_opacity"), 0.0, 1.0, 0.05, "cross_opacity")
	controls["cross_spacing"] = _make_spin(_crosshair_val("cross_spacing"), 0.0, 10.0, 0.5, "cross_spacing")
	controls["top_line_enabled"] = _make_toggle("top_line_enabled", _crosshair_val("top_line_enabled"))
	controls["cross_rotation"] = _make_spin(_crosshair_val("cross_rotation"), 0.0, 360.0, 1.0, "cross_rotation")
	controls["cross_contrast"] = _make_toggle("cross_contrast", _crosshair_val("cross_contrast"))
	controls["dot_enabled"] = _make_toggle("dot_enabled", _crosshair_val("dot_enabled"))
	controls["dot_color"] = _make_color("dot_color", _crosshair_val("dot_color"))
	controls["dot_size"] = _make_spin(_crosshair_val("dot_size"), 0.0, 40.0, 1.0, "dot_size")
	controls["dot_opacity"] = _make_spin(_crosshair_val("dot_opacity"), 0.0, 1.0, 0.05, "dot_opacity")
	controls["dot_rotation"] = _make_spin(_crosshair_val("dot_rotation"), 0.0, 45.0, 1.0, "dot_rotation")
	controls["cross_dot_collision"] = _make_toggle("cross_dot_collision", _crosshair_val("cross_dot_collision"))
	controls["dot_contrast"] = _make_toggle("dot_contrast", _crosshair_val("dot_contrast"))

	# Every option is a row with its own undo, so one setting can go back to its
	# default without disturbing the rest.
	# Rows that cannot show anywhere while their own switch is off read dim: the cross's
	# geometry with the cross off, the dot's with the dot off. The two dynamic-contrast
	# toggles go with them, because contrast is applied to a shape that is not drawn.
	for field in ["cross_color", "cross_length", "cross_thickness", "cross_opacity",
			"cross_spacing", "cross_rotation", "top_line_enabled", "cross_contrast"]:
		_tag_needs(controls[field], ["cross_enabled"])
	for field in ["dot_color", "dot_size", "dot_opacity", "dot_rotation",
			"cross_dot_collision", "dot_contrast"]:
		_tag_needs(controls[field], ["dot_enabled"])
	_wire_needs(controls, _crosshair_val)

	var cross_rows := _crosshair_rows(controls, [
		["Show Cross", "cross_enabled"],
		["Cross Colour", "cross_color"],
		["Cross Length", "cross_length"],
		["Cross Thickness", "cross_thickness"],
		["Cross Opacity", "cross_opacity"],
		["Cross Spacing", "cross_spacing"],
		["Cross Rotation", "cross_rotation"],
		["Cross Top Line", "top_line_enabled"],
		["Cross Dynamic Contrast", "cross_contrast"],
	])
	var dot_rows := _crosshair_rows(controls, [
		["Show Dot", "dot_enabled"],
		["Dot Colour", "dot_color"],
		["Dot Size", "dot_size"],
		["Dot Opacity", "dot_opacity"],
		["Dot Rotation", "dot_rotation"],
		["Dot Collision", "cross_dot_collision"],
		["Dot Dynamic Contrast", "dot_contrast"],
	])

	var codec := {
		"export": _export_crosshair_code,
		"import": _import_crosshair_code,
		"refresh": func(): _cross_refresh_controls(controls),
		"hint": crosshair_hint,
	}

	return [
		["", [["", preview, null, "span"]]],
		["", _interleave(cross_rows, dot_rows)],
		["", [], codec],
		["", [["", crosshair_hint, null, "span"]]],
	]

# Rows for the crosshair page: [label, widget, undo]. The undo puts that one
# option back at its default, which is what the reference's per-row button does.
func _crosshair_rows(controls: Dictionary, pairs: Array) -> Array:
	var rows: Array = []
	for pair in pairs:
		var field := String(pair[1])
		rows.append([String(pair[0]), controls[field], func(f := field): _reset_crosshair_field(f, controls)])
	return rows

func _reset_crosshair_field(field: String, controls: Dictionary) -> void:
	if crosshair_node:
		crosshair_node.set(field, _crosshair_defaults[field])
	_cross_refresh_controls(controls)
	_schedule_save()

func _build_block_outline_sections() -> Array:
	var u := _ui_scale()
	# Status hint for import/export feedback, as the last row of the list.
	var outline_hint := _make_hint_label(u)

	var controls := {}
	controls["outline_enabled"] = _make_toggle_outline("outline_enabled", _block_outline_val("outline_enabled"))
	controls["outline_color"] = _make_color_outline("outline_color", _block_outline_val("outline_color"))
	controls["outline_thickness"] = _make_spin_outline(_block_outline_val("outline_thickness"), 0.0, 0.99, 0.01, "outline_thickness")
	controls["outline_opacity"] = _make_spin_outline(_block_outline_val("outline_opacity"), 0.0, 1.0, 0.05, "outline_opacity")
	controls["outline_pulse_enabled"] = _make_toggle_outline("outline_pulse_enabled", _block_outline_val("outline_pulse_enabled"))
	controls["outline_pulse_speed"] = _make_spin_outline(_block_outline_val("outline_pulse_speed"), 0.5, 10.0, 0.5, "outline_pulse_speed")
	controls["outline_pulse_min_opacity"] = _make_spin_outline(_block_outline_val("outline_pulse_min_opacity"), 0.0, 1.0, 0.05, "outline_pulse_min_opacity")
	controls["outline_pulse_max_opacity"] = _make_spin_outline(_block_outline_val("outline_pulse_max_opacity"), 0.0, 1.0, 0.05, "outline_pulse_max_opacity")
	controls["fill_enabled"] = _make_toggle_outline("fill_enabled", _block_outline_val("fill_enabled"))
	controls["fill_color"] = _make_color_outline("fill_color", _block_outline_val("fill_color"))
	controls["fill_opacity"] = _make_spin_outline(_block_outline_val("fill_opacity"), 0.0, 1.0, 0.05, "fill_opacity")
	controls["fill_pulse_enabled"] = _make_toggle_outline("fill_pulse_enabled", _block_outline_val("fill_pulse_enabled"))
	controls["fill_pulse_speed"] = _make_spin_outline(_block_outline_val("fill_pulse_speed"), 0.5, 10.0, 0.5, "fill_pulse_speed")
	controls["fill_pulse_min_opacity"] = _make_spin_outline(_block_outline_val("fill_pulse_min_opacity"), 0.0, 1.0, 0.05, "fill_pulse_min_opacity")
	controls["fill_pulse_max_opacity"] = _make_spin_outline(_block_outline_val("fill_pulse_max_opacity"), 0.0, 1.0, 0.05, "fill_pulse_max_opacity")

	# Every option is a row with its own undo, so one setting can go back to its
	# default without disturbing the rest.
	# The outline's own look with the outline off, the pulse rows with the pulse off, and
	# the same for the overlay: each of these would change a value that nothing draws.
	for field in ["outline_color", "outline_thickness", "outline_opacity",
			"outline_pulse_enabled"]:
		_tag_needs(controls[field], ["outline_enabled"])
	for field in ["outline_pulse_speed", "outline_pulse_min_opacity",
			"outline_pulse_max_opacity"]:
		_tag_needs(controls[field], ["outline_enabled", "outline_pulse_enabled"])
	for field in ["fill_color", "fill_opacity", "fill_pulse_enabled"]:
		_tag_needs(controls[field], ["fill_enabled"])
	for field in ["fill_pulse_speed", "fill_pulse_min_opacity", "fill_pulse_max_opacity"]:
		_tag_needs(controls[field], ["fill_enabled", "fill_pulse_enabled"])
	_wire_needs(controls, _block_outline_val)

	var outline_rows := _block_outline_rows(controls, [
		["Show Outline", "outline_enabled"],
		["Outline Colour", "outline_color"],
		["Outline Thickness", "outline_thickness"],
		["Outline Opacity", "outline_opacity"],
		["Outline Pulse", "outline_pulse_enabled"],
		["Outline Pulse Speed", "outline_pulse_speed"],
		["Outline Pulse Min", "outline_pulse_min_opacity"],
		["Outline Pulse Max", "outline_pulse_max_opacity"],
	])
	var fill_rows := _block_outline_rows(controls, [
		["Show Overlay", "fill_enabled"],
		["Overlay Colour", "fill_color"],
		["Overlay Opacity", "fill_opacity"],
		["Overlay Pulse", "fill_pulse_enabled"],
		["Overlay Pulse Speed", "fill_pulse_speed"],
		["Overlay Pulse Min", "fill_pulse_min_opacity"],
		["Overlay Pulse Max", "fill_pulse_max_opacity"],
	])

	var codec := {
		"export": _export_block_outline_code,
		"import": _import_block_outline_code,
		"refresh": func(): _block_outline_refresh_controls(controls),
		"hint": outline_hint,
	}

	return [
		["", _interleave(outline_rows, fill_rows)],
		["", [], codec],
		["", [["", outline_hint, null, "span"]]],
	]

# Rows for the block outline page: [label, widget, undo], the undo restoring
# that one option.
func _block_outline_rows(controls: Dictionary, pairs: Array) -> Array:
	var rows: Array = []
	for pair in pairs:
		var field := String(pair[1])
		rows.append([String(pair[0]), controls[field], func(f := field): _reset_block_outline_field(f, controls)])
	return rows

func _reset_block_outline_field(field: String, controls: Dictionary) -> void:
	if block_outline_node:
		block_outline_node.set(field, _block_outline_defaults[field])
	_block_outline_refresh_controls(controls)
	_schedule_save()

func _block_outline_val(field: String) -> Variant:
	return block_outline_node.get(field) if block_outline_node else _block_outline_defaults[field]

func _block_outline_set(field: String, value):
	if block_outline_node:
		block_outline_node.set(field, value)
	_schedule_save()

func _crosshair_val(field: String) -> Variant:
	return crosshair_node.get(field) if crosshair_node else _crosshair_defaults[field]

func _cross_set(field: String, value):
	if crosshair_node:
		crosshair_node.set(field, value)
	_schedule_save()

func _make_spin(value: float, min_value: float, max_value: float, step: float, field: String) -> Control:
	var control := _make_slider(value, min_value, max_value, step,
		func(v: float): _cross_set(field, v))
	control.set_meta("option", field)
	return control

func _make_spin_outline(value: float, min_value: float, max_value: float, step: float, field: String) -> Control:
	var control := _make_slider(value, min_value, max_value, step,
		func(v: float): _block_outline_set(field, v))
	control.set_meta("option", field)
	return control

## The spacings the far field can be built at: a power of two that divides a
## 256-block tile, nearest to the request, ties to the smaller. The engine applies the
## same rule in `lod_snap_spacing`, which is the authority -- this one exists so the
## row can show the value the geometry is actually built at instead of the one the
## drag passed through.
func _snap_lod_spacing(blocks: int) -> int:
	var wanted := clampi(blocks, 2, 256)
	var best := 256
	var best_gap := 256
	var spacing := 256
	while spacing >= 2:
		var gap: int = absi(wanted - spacing)
		if gap < best_gap or (gap == best_gap and spacing < best):
			best = spacing
			best_gap = gap
		spacing = int(spacing / 2.0)
	return best


func _make_slider(value: float, min_value: float, max_value: float, step: float, setter: Callable, suffix := "") -> Control:
	var s := _ui_scale()
	var box := Control.new()
	var slider := HSlider.new()
	slider.set_anchors_preset(Control.PRESET_FULL_RECT)
	slider.min_value = min_value
	slider.max_value = max_value
	slider.step = step
	slider.value = value
	slider.custom_minimum_size = Vector2(0, UNIT_BUTTON_H * s)
	# The track is one flat stylebox: it is not what answers the pointer, so it
	# has no highlighted twin (the thumb does, below).
	slider.add_theme_stylebox_override("slider", _slider_track_style())
	# Suppress the separate "grabber_area" fill (Godot would draw a second
	# background for the portion left of the grabber) - we only want one.
	slider.add_theme_stylebox_override("grabber_area", StyleBoxEmpty.new())
	slider.add_theme_stylebox_override("grabber_area_highlight", StyleBoxEmpty.new())
	_style_slider_thumb(slider)
	var label := Label.new()
	label.set_anchors_preset(Control.PRESET_FULL_RECT)
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	label.add_theme_font_override("font", MUNRO_FONT)
	label.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	label.add_theme_color_override("font_color", Color.WHITE)
	label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(slider)
	box.add_child(label)
	box.set_meta("slider", slider)
	box.set_meta("value_label", label)
	box.custom_minimum_size = Vector2(0, UNIT_BUTTON_H * s)
	# The text is the row's label plus the value on the track, exactly like a
	# vanilla slider, and _row_value keeps the label on when the value changes.
	_row_value(box, _format_slider_value(value, step) + suffix)
	slider.value_changed.connect(func(v: float):
		_row_value(box, _format_slider_value(v, step) + suffix)
		setter.call(v))
	return box

# The thumb, and the two states the engine swaps it for: hovering (or focusing)
# the slider brightens the HANDLE, and an uneditable slider (mipmap bias with
# mipmaps off) draws its handle from the disabled icon â€” the track underneath is
# left alone in every one of them.
func _style_slider_thumb(slider: HSlider) -> void:
	slider.add_theme_icon_override("grabber", _scaled_thumb_tex())
	slider.add_theme_icon_override("grabber_highlight", _scaled_thumb_tex(1.2))
	slider.add_theme_icon_override("grabber_disabled", _scaled_thumb_tex(0.7))
	slider.add_theme_constant_override("grabber_offset", 0)
	# The thumb's travel span is the track's width minus the icon's own, so its
	# leftmost pixel lands on the track's leftmost pixel at the minimum and its
	# rightmost on the track's rightmost at the maximum. Centring the icon on the
	# value instead (center_grabber) hangs half of it off each end of the track.
	slider.add_theme_constant_override("center_grabber", 0)

# The slider's track and thumb are the interface's own art; UIArt owns the
# pre-scaling and the margins (see the note there about the 20 px source and the
# black seam a raw margin draws).
func _slider_track_style() -> StyleBoxTexture:
	return UIArt.slider_track(_ui_scale())

func _scaled_thumb_tex(tint := 1.0) -> Texture2D:
	return UIArt.slider_thumb(_ui_scale(), tint)

func _format_slider_value(v: float, step: float) -> String:
	var decimals := 0
	var st := step
	while st < 1.0 and decimals < 6:
		st *= 10.0
		decimals += 1
	return ("%." + str(decimals) + "f") % v

func _make_color(field: String, value: Color) -> ColorPickerButton:
	var cp := ColorPickerButton.new()
	cp.color = value
	cp.set_meta("option", field)
	_style_button(cp, UNIT_OPTION_W)
	_add_color_caption(cp)
	cp.color_changed.connect(func(c: Color):
		_cross_set(field, c))
	return cp

func _make_color_outline(field: String, value: Color) -> ColorPickerButton:
	var cp := ColorPickerButton.new()
	cp.color = value
	cp.set_meta("option", field)
	_style_button(cp, UNIT_OPTION_W)
	_add_color_caption(cp)
	cp.color_changed.connect(func(c: Color):
		_block_outline_set(field, c))
	return cp

# A colour row shows its colour as the swatch and its name on top of it. The
# swatch is painted over the button's own text, so the caption is a child Label â€”
# outlined, because the colour underneath can be any colour at all.
func _add_color_caption(cp: ColorPickerButton) -> void:
	var u := _ui_scale()
	cp.text = ""
	var caption := Label.new()
	caption.set_anchors_preset(Control.PRESET_FULL_RECT)
	caption.offset_left = UNIT_BOX_PAD * u
	caption.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
	caption.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	caption.add_theme_font_override("font", MUNRO_FONT)
	caption.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	caption.add_theme_color_override("font_color", Color.WHITE)
	caption.add_theme_color_override("font_outline_color", Color(0.0, 0.0, 0.0, 0.9))
	caption.add_theme_constant_override("outline_size", maxi(1, int(round(2.0 * u))))
	caption.mouse_filter = Control.MOUSE_FILTER_IGNORE
	cp.add_child(caption)
	cp.set_meta("caption_label", caption)

func _make_toggle(field: String, value: bool) -> Button:
	var btn := Button.new()
	btn.set_meta("option", field)
	btn.text = "On" if value else "Off"
	_style_button(btn, UNIT_OPTION_W)
	btn.pressed.connect(func():
		var nxt := not bool(_crosshair_val(field))
		_cross_set(field, nxt)
		_row_value(btn, "On" if nxt else "Off"))
	return btn

func _make_toggle_outline(field: String, value: bool) -> Button:
	var btn := Button.new()
	btn.set_meta("option", field)
	btn.text = "On" if value else "Off"
	_style_button(btn, UNIT_OPTION_W)
	btn.pressed.connect(func():
		var nxt := not bool(_block_outline_val(field))
		_block_outline_set(field, nxt)
		_row_value(btn, "On" if nxt else "Off"))
	return btn

# A row whose value can change nothing while another option is off reads dim. The rule is
# tagged on the widget rather than built into it, so the slider, the colour swatch and the
# toggle all dim the same way and none of them has to know what it is attached to.
func _tag_needs(control: Control, needs: Array) -> Control:
	control.set_meta("needs", needs)
	return control

func _repaint_needs(controls: Dictionary, read: Callable) -> void:
	for field in controls:
		var control: Control = controls[field]
		if not control.has_meta("needs"):
			continue
		var on := true
		for need in control.get_meta("needs"):
			var value: Variant = read.call(String(need))
			on = on and (bool(value) if value is bool else not is_zero_approx(float(value)))
		control.modulate = Color(1.0, 1.0, 1.0, 1.0 if on else DEPENDENT_ALPHA)

# Paint the tags now and again on every press of the switch they name: from this page, a
# press is the only way one of these options can change.
func _wire_needs(controls: Dictionary, read: Callable) -> void:
	var repaint := func() -> void:
		_repaint_needs(controls, read)
	_repaint_needs(controls, read)
	for field in controls:
		var control: Control = controls[field]
		if not control.has_meta("needs"):
			continue
		for need in control.get_meta("needs"):
			var switch: Variant = controls.get(String(need), null)
			if switch is Button and not (switch as Button).pressed.is_connected(repaint):
				(switch as Button).pressed.connect(repaint)

func _cross_refresh_controls(controls: Dictionary):
	for k in controls:
		var v = crosshair_node.get(k) if crosshair_node else _crosshair_defaults[k]
		var c: Control = controls[k]
		if c is Button:
			_row_value(c, "On" if v else "Off")
		elif c is SpinBox:
			c.value = v
		elif c.has_meta("slider"):
			c.get_meta("slider").value = v
		elif c is ColorPickerButton:
			c.color = v
	_repaint_needs(controls, _crosshair_val)

func _block_outline_refresh_controls(controls: Dictionary):
	for k in controls:
		var v = block_outline_node.get(k) if block_outline_node else _block_outline_defaults[k]
		var c: Control = controls[k]
		if c is Button:
			_row_value(c, "On" if v else "Off")
		elif c is SpinBox:
			c.value = v
		elif c.has_meta("slider"):
			c.get_meta("slider").value = v
		elif c is ColorPickerButton:
			c.color = v
	_repaint_needs(controls, _block_outline_val)

func _cloud_day_color() -> Color:
	return cloud_layer_node.day_color if cloud_layer_node else _default_day_cloud

func _cloud_night_color() -> Color:
	return cloud_layer_node.night_color if cloud_layer_node else _default_night_cloud

func _set_cloud_day_color(color: Color) -> void:
	if cloud_layer_node:
		cloud_layer_node.day_color = color

func _set_cloud_night_color(color: Color) -> void:
	if cloud_layer_node:
		cloud_layer_node.night_color = color

func _cloud_layers_value() -> int:
	return cloud_layer_node.cloud_layers if cloud_layer_node else _default_cloud_layers

func _cloud_spacing_value() -> float:
	return cloud_layer_node.cloud_layer_spacing if cloud_layer_node else _default_cloud_spacing

func _set_cloud_layers(value: int) -> void:
	if cloud_layer_node:
		cloud_layer_node.set_cloud_layers(value)

func _set_cloud_layer_spacing(value: float) -> void:
	if cloud_layer_node:
		cloud_layer_node.set_cloud_layer_spacing(value)

func _sync_sky_visuals() -> void:
	for sync in _sky_visual_syncs:
		sync.call()

func _build_sky_sections() -> Array:
	var day_color := ColorPickerButton.new()
	day_color.color = chunk_manager.get_day_zenith_color()
	_style_button(day_color, UNIT_OPTION_W)
	_add_color_caption(day_color)
	day_color.color_changed.connect(func(c: Color):
		chunk_manager.set_day_zenith_color(c)
		_schedule_save())
	var day_reset := func():
		day_color.color = _default_day_zenith
		chunk_manager.set_day_zenith_color(_default_day_zenith)
		_schedule_save()

	var night_color := ColorPickerButton.new()
	night_color.color = chunk_manager.get_night_zenith_color()
	_style_button(night_color, UNIT_OPTION_W)
	_add_color_caption(night_color)
	night_color.color_changed.connect(func(c: Color):
		chunk_manager.set_night_zenith_color(c)
		_schedule_save())
	var night_reset := func():
		night_color.color = _default_night_zenith
		chunk_manager.set_night_zenith_color(_default_night_zenith)
		_schedule_save()

	var day_horizon := ColorPickerButton.new()
	day_horizon.color = chunk_manager.get_day_horizon_color()
	_style_button(day_horizon, UNIT_OPTION_W)
	_add_color_caption(day_horizon)
	var variant_text := ""
	for variant in DAY_HORIZON_VARIANTS:
		variant_text += ("  #" if variant_text != "" else "#") + variant
	day_horizon.tooltip_text = "Saved day-horizon variants: " + variant_text
	day_horizon.color_changed.connect(func(c: Color):
		chunk_manager.set_day_horizon_color(c)
		_schedule_save())
	var day_horizon_reset := func():
		day_horizon.color = _default_day_horizon
		chunk_manager.set_day_horizon_color(_default_day_horizon)
		_schedule_save()

	var night_horizon := ColorPickerButton.new()
	night_horizon.color = chunk_manager.get_night_horizon_color()
	_style_button(night_horizon, UNIT_OPTION_W)
	_add_color_caption(night_horizon)
	night_horizon.color_changed.connect(func(c: Color):
		chunk_manager.set_night_horizon_color(c)
		_schedule_save())
	var night_horizon_reset := func():
		night_horizon.color = _default_night_horizon
		chunk_manager.set_night_horizon_color(_default_night_horizon)
		_schedule_save()

	var day_cloud := ColorPickerButton.new()
	day_cloud.color = _cloud_day_color()
	_style_button(day_cloud, UNIT_OPTION_W)
	_add_color_caption(day_cloud)
	day_cloud.color_changed.connect(func(c: Color):
		_set_cloud_day_color(c)
		_schedule_save())
	var day_cloud_reset := func():
		day_cloud.color = _default_day_cloud
		_set_cloud_day_color(_default_day_cloud)
		_schedule_save()

	var night_cloud := ColorPickerButton.new()
	night_cloud.color = _cloud_night_color()
	_style_button(night_cloud, UNIT_OPTION_W)
	_add_color_caption(night_cloud)
	night_cloud.color_changed.connect(func(c: Color):
		_set_cloud_night_color(c)
		_schedule_save())
	var night_cloud_reset := func():
		night_cloud.color = _default_night_cloud
		_set_cloud_night_color(_default_night_cloud)
		_schedule_save()

	var cloud_layers_slider := _make_slider(float(_cloud_layers_value()), 0.0, 3.0, 1.0,
		func(v: float):
			_set_cloud_layers(int(v))
			_schedule_save())
	var cloud_layers_reset := func():
		cloud_layers_slider.get_meta("slider").value = _default_cloud_layers
		_set_cloud_layers(_default_cloud_layers)
		_schedule_save()

	var cloud_spacing_slider := _make_slider(_cloud_spacing_value(), 16.0, 512.0, 16.0,
		func(v: float):
			_set_cloud_layer_spacing(v)
			_schedule_save(), " blocks")
	var cloud_spacing_reset := func():
		cloud_spacing_slider.get_meta("slider").value = _default_cloud_spacing
		_set_cloud_layer_spacing(_default_cloud_spacing)
		_schedule_save()

	var godrays_btn := Button.new()
	var godrays_enabled: bool = godrays_node.visible if godrays_node else _default_godrays
	_row_value(godrays_btn, "On" if godrays_enabled else "Off")
	_style_button(godrays_btn, 180.0)
	godrays_btn.pressed.connect(func():
		var next: bool = not (godrays_node.visible if godrays_node else _default_godrays)
		if godrays_node:
			godrays_node.visible = next
		_row_value(godrays_btn, "On" if next else "Off")
		_schedule_save())
	var godrays_reset := func():
		if godrays_node:
			godrays_node.visible = _default_godrays
		_row_value(godrays_btn, "On" if _default_godrays else "Off")
		_schedule_save()

	var godrays_quality_slider := _make_slider(
		float(godrays_node.quality if godrays_node else _default_godrays_quality),
		25.0, 200.0, 25.0,
		func(v: float):
			if godrays_node:
				godrays_node.quality = int(v)
			_schedule_save(), "%")
	var godrays_quality_reset := func():
		godrays_quality_slider.get_meta("slider").value = _default_godrays_quality
		if godrays_node:
			godrays_node.quality = _default_godrays_quality
		_schedule_save()


	_sky_visual_syncs.append(func(): day_color.color = chunk_manager.get_day_zenith_color())
	_sky_visual_syncs.append(func(): night_color.color = chunk_manager.get_night_zenith_color())
	_sky_visual_syncs.append(func(): day_horizon.color = chunk_manager.get_day_horizon_color())
	_sky_visual_syncs.append(func(): night_horizon.color = chunk_manager.get_night_horizon_color())
	_sky_visual_syncs.append(func(): day_cloud.color = _cloud_day_color())
	_sky_visual_syncs.append(func(): night_cloud.color = _cloud_night_color())
	_sky_visual_syncs.append(func(): cloud_layers_slider.get_meta("slider").value = float(_cloud_layers_value()))
	_sky_visual_syncs.append(func(): cloud_spacing_slider.get_meta("slider").value = _cloud_spacing_value())
	_sky_visual_syncs.append(func(): _row_value(godrays_btn, "On" if (godrays_node.visible if godrays_node else _default_godrays) else "Off"))
	_sky_visual_syncs.append(func(): godrays_quality_slider.get_meta("slider").value = float(godrays_node.quality if godrays_node else _default_godrays_quality))

	return [
		["", [
			["God Rays", godrays_btn, godrays_reset],
			["God Ray Quality", godrays_quality_slider, godrays_quality_reset],
			["Day Sky Color", day_color, day_reset],
			["Day Horizon", day_horizon, day_horizon_reset],
			["Night Sky Color", night_color, night_reset],
			["Night Horizon", night_horizon, night_horizon_reset],
			["Day Cloud Colour", day_cloud, day_cloud_reset],
			["Night Cloud Colour", night_cloud, night_cloud_reset],
			["Cloud Layers", cloud_layers_slider, cloud_layers_reset],
			["Cloud Layer Spacing", cloud_spacing_slider, cloud_spacing_reset],
		]],
	]

func _build_lighting_sections() -> Array:
	var u := _ui_scale()
	# Status hint for import/export feedback, as the last row of the list.
	var hint := _make_hint_label(u)

	# These were the old Sky -> Day/Night Sky Color rows. They tint the ground's
	# sky light, not the zenith, so they belong with the other light controls.
	var day_ground := ColorPickerButton.new()
	_style_button(day_ground, UNIT_OPTION_W)
	_add_color_caption(day_ground)
	day_ground.color = chunk_manager.get_day_sky_color()
	day_ground.color_changed.connect(func(c: Color):
		chunk_manager.set_day_sky_color(c)
		_schedule_save())
	var day_ground_reset := func():
		day_ground.color = _default_day_sky
		chunk_manager.set_day_sky_color(_default_day_sky)
		_schedule_save()

	var night_ground := ColorPickerButton.new()
	_style_button(night_ground, UNIT_OPTION_W)
	_add_color_caption(night_ground)
	night_ground.color = chunk_manager.get_night_sky_color()
	night_ground.color_changed.connect(func(c: Color):
		chunk_manager.set_night_sky_color(c)
		_schedule_save())
	var night_ground_reset := func():
		night_ground.color = _default_night_sky
		chunk_manager.set_night_sky_color(_default_night_sky)
		_schedule_save()

	_sky_visual_syncs.append(func(): day_ground.color = chunk_manager.get_day_sky_color())
	_sky_visual_syncs.append(func(): night_ground.color = chunk_manager.get_night_sky_color())

	var ao_color := ColorPickerButton.new()
	_style_button(ao_color, UNIT_OPTION_W)
	_add_color_caption(ao_color)
	ao_color.color = chunk_manager.get_ao_color()
	ao_color.color_changed.connect(func(c: Color):
		chunk_manager.set_ao_color(c)
		_schedule_save())
	var ao_reset := func():
		ao_color.color = _default_ao_color
		chunk_manager.set_ao_color(_default_ao_color)
		_schedule_save()

	var ao_strength := _make_slider(chunk_manager.get_ao_strength(), 0.0, 2.0, 0.05,
		func(v: float):
			chunk_manager.set_ao_strength(v)
			_schedule_save())
	var ao_strength_reset := func():
		ao_strength.get_meta("slider").value = _default_ao_strength
		chunk_manager.set_ao_strength(_default_ao_strength)
		_schedule_save()

	var dark_color := ColorPickerButton.new()
	_style_button(dark_color, UNIT_OPTION_W)
	_add_color_caption(dark_color)
	dark_color.color = chunk_manager.get_darkness_color()
	dark_color.color_changed.connect(func(c: Color):
		chunk_manager.set_darkness_color(c)
		_schedule_save())
	var dark_reset := func():
		dark_color.color = _default_darkness_color
		chunk_manager.set_darkness_color(_default_darkness_color)
		_schedule_save()

	var contrast := _make_slider(chunk_manager.get_contrast(), 0.0, 2.0, 0.05,
		func(v: float):
			chunk_manager.set_contrast(v)
			_schedule_save())
	var contrast_reset := func():
		contrast.get_meta("slider").value = _default_contrast
		chunk_manager.set_contrast(_default_contrast)
		_schedule_save()

	var saturation := _make_slider(chunk_manager.get_saturation(), 0.0, 2.0, 0.05,
		func(v: float):
			chunk_manager.set_saturation(v)
			_schedule_save())
	var saturation_reset := func():
		saturation.get_meta("slider").value = _default_saturation
		chunk_manager.set_saturation(_default_saturation)
		_schedule_save()

	var smooth_lighting := Button.new()
	_row_value(smooth_lighting, "On" if chunk_manager.get_smooth_lighting() else "Off")
	_style_button(smooth_lighting, 180.0)
	# Note: Smooth lighting setting only takes effect on game restart
	smooth_lighting.pressed.connect(func():
		chunk_manager.set_smooth_lighting(not chunk_manager.get_smooth_lighting())
		_row_value(smooth_lighting, "On" if chunk_manager.get_smooth_lighting() else "Off")
		_schedule_save())
	var smooth_lighting_reset := func():
		chunk_manager.set_smooth_lighting(_default_smooth_lighting)
		_row_value(smooth_lighting, "On" if _default_smooth_lighting else "Off")
		_schedule_save()

	# The level-of-detail ladder and the far field, moved here from Render: how much
	# of the world past the loaded chunks is drawn, and how finely. They are their own
	# group so the area still reads as light, tone and then detail.
	var lod_dist := _make_slider(chunk_manager.get_lod_distance(), 0.0, 64.0, 1.0,
		func(v: float):
			chunk_manager.set_lod_distance(int(v))
			_schedule_save(), " chunks")
	var lod_reset := func():
		lod_dist.get_meta("slider").value = _default_lod_distance
		chunk_manager.set_lod_distance(_default_lod_distance)
		_schedule_save()

	var lod_detail := _make_slider(chunk_manager.get_lod_detail_level(), 0.125, 1.0, 0.005,
		func(v: float):
			chunk_manager.set_lod_detail_level(v)
			_schedule_save())
	var lod_detail_reset := func():
		lod_detail.get_meta("slider").value = _default_lod_detail
		chunk_manager.set_lod_detail_level(_default_lod_detail)
		_schedule_save()

	var far_lod_dist := _make_slider(chunk_manager.get_far_lod_distance(), 0.0, 64.0, 1.0,
		func(v: float):
			chunk_manager.set_far_lod_distance(int(v))
			_schedule_save(), " chunks")
	var far_lod_reset := func():
		far_lod_dist.get_meta("slider").value = _default_far_lod_distance
		chunk_manager.set_far_lod_distance(_default_far_lod_distance)
		_schedule_save()

	var far_lod_detail := _make_slider(chunk_manager.get_far_lod_detail_level(), 0.125, 1.0, 0.005,
		func(v: float):
			chunk_manager.set_far_lod_detail_level(v)
			_schedule_save())
	var far_lod_detail_reset := func():
		far_lod_detail.get_meta("slider").value = _default_far_lod_detail
		chunk_manager.set_far_lod_detail_level(_default_far_lod_detail)
		_schedule_save()

	var far_mode_btn := _make_widget_button("", 180.0)
	var far_mode_names := ["Off", "Seed Grid"]
	_row_value(far_mode_btn, far_mode_names[1] if chunk_manager.get_lod_grid_enabled() else far_mode_names[0])
	far_mode_btn.pressed.connect(func():
		var next: bool = not chunk_manager.get_lod_grid_enabled()
		chunk_manager.set_lod_grid_enabled(next)
		_row_value(far_mode_btn, far_mode_names[1] if next else far_mode_names[0])
		_schedule_save())
	var far_mode_reset := func():
		chunk_manager.set_lod_grid_enabled(_default_lod_grid_enabled)
		_row_value(far_mode_btn, far_mode_names[1] if _default_lod_grid_enabled else far_mode_names[0])
		_schedule_save()

	var far_spacing := _make_slider(chunk_manager.get_lod_grid_spacing(), 8.0, 128.0, 8.0,
		func(v: float):
			chunk_manager.set_lod_grid_spacing(int(v))
			_schedule_save(), " blocks")
	# A spacing only builds when it DIVIDES a 256-block tile. Anything else leaves the
	# tile's edge off the node lattice its neighbours share, and the builder refuses the
	# tile -- which it has to, and silently: the tile comes back empty, the mode counts
	# it as built, and that level's ground is simply not drawn, so the slider used to
	# look like it had four working values. The row snaps the drag onto the values that
	# work and shows the snapped one, rather than displaying a number the geometry is
	# not built at.
	#
	# This is a DETAIL setting and not a distance one: the level ladder doubles from
	# here and is capped at the tile, with the outermost level a tile wide at every
	# base (see LodGrid's spacing rule), so `Far Reach` is what moves the horizon and
	# this only says how finely the bands nearer than it are drawn.
	far_spacing.get_meta("slider").value_changed.connect(func(v: float):
		var snapped_value := _snap_lod_spacing(int(v))
		# Assigning the snapped value re-enters this handler once, with a value that is
		# already snapped, so the correction settles after one pass and the track (and the
		# label, which the slider's own handler writes) shows what will be built.
		if snapped_value != int(v):
			far_spacing.get_meta("slider").value = float(snapped_value))
	var far_spacing_reset := func():
		far_spacing.get_meta("slider").value = _default_lod_grid_spacing
		chunk_manager.set_lod_grid_spacing(_default_lod_grid_spacing)
		_schedule_save()

	# How far the far field goes, as blocks PAST what the level ladder already
	# reaches. The extra distance is drawn at the outermost spacing (256 blocks a
	# tile, one quad each), which is what makes this knob nearly free to turn: the
	# same 256 blocks at the innermost spacing would be a tile of 4,096 quads.
	var far_reach := _make_slider(float(chunk_manager.get_lod_grid_outer_rings()) * FAR_RING_BLOCKS,
		0.0, 25600.0, 256.0,
		func(v: float):
			chunk_manager.set_lod_grid_outer_rings(int(v / FAR_RING_BLOCKS))
			_schedule_save(), " blocks")
	var far_reach_reset := func():
		far_reach.get_meta("slider").value = float(_default_lod_grid_outer) * FAR_RING_BLOCKS
		chunk_manager.set_lod_grid_outer_rings(_default_lod_grid_outer)
		_schedule_save()

	var codec := {
		"export": _export_lighting_code,
		"import": _import_lighting_code,
		"refresh": func():
			ao_color.color = chunk_manager.get_ao_color()
			ao_strength.get_meta("slider").value = chunk_manager.get_ao_strength()
			dark_color.color = chunk_manager.get_darkness_color()
			contrast.get_meta("slider").value = chunk_manager.get_contrast()
			saturation.get_meta("slider").value = chunk_manager.get_saturation()
			_row_value(smooth_lighting, "On" if chunk_manager.get_smooth_lighting() else "Off")
			# The LOD block travels in this code now, so its rows are this refresh's
			# business too.
			lod_dist.get_meta("slider").value = float(chunk_manager.get_lod_distance())
			lod_detail.get_meta("slider").value = chunk_manager.get_lod_detail_level()
			far_lod_dist.get_meta("slider").value = float(chunk_manager.get_far_lod_distance())
			far_lod_detail.get_meta("slider").value = chunk_manager.get_far_lod_detail_level()
			_row_value(far_mode_btn, far_mode_names[1] if chunk_manager.get_lod_grid_enabled() else far_mode_names[0])
			far_spacing.get_meta("slider").value = float(chunk_manager.get_lod_grid_spacing())
			far_reach.get_meta("slider").value = float(chunk_manager.get_lod_grid_outer_rings()) * FAR_RING_BLOCKS
			_sync_sky_visuals(),
		"hint": hint,
	}

	return [
		["Light", [
			["Day Ground Light", day_ground, day_ground_reset],
			["Night Ground Light", night_ground, night_ground_reset],
			["AO Colour", ao_color, ao_reset],
			["AO Strength", ao_strength, ao_strength_reset],
			["Darkness Colour", dark_color, dark_reset],
			["Smooth Lighting", smooth_lighting, smooth_lighting_reset],
		]],
		["Image", [
			["Contrast", contrast, contrast_reset],
			["Saturation", saturation, saturation_reset],
		]],
		["Level of Detail", [
			["LOD Distance", lod_dist, lod_reset],
			["LOD Detail Level", lod_detail, lod_detail_reset],
			["Far LOD Distance", far_lod_dist, far_lod_reset],
			["Far LOD Detail Level", far_lod_detail, far_lod_detail_reset],
			["Far Mode", far_mode_btn, far_mode_reset],
			["Far Grid Spacing", far_spacing, far_spacing_reset],
			["Far Reach", far_reach, far_reach_reset],
		]],
		["", [], codec],
		["", [["", hint, null, "span"]]],
	]

func _build_render_sections() -> Array:
	var u := _ui_scale()
	# Status hint for import/export feedback, as the last row of the list.
	var hint := _make_hint_label(u)

	var fog_mode_btn := _make_button("", 180.0)
	var fog_mode_names := ["Off", "Edge", "Linear", "Exponential"]
	_row_value(fog_mode_btn, fog_mode_names[chunk_manager.get_fog_mode()])
	fog_mode_btn.pressed.connect(func():
		var current: int = chunk_manager.get_fog_mode()
		var next: int = (current + 1) % fog_mode_names.size()
		chunk_manager.set_fog_mode(next)
		_row_value(fog_mode_btn, fog_mode_names[next])
		_schedule_save())
	var fog_mode_reset := func():
		chunk_manager.set_fog_mode(_default_fog_mode)
		_row_value(fog_mode_btn, fog_mode_names[_default_fog_mode])
		_schedule_save()

	# Viewport.msaa_3d enum values (0=disabled, 1=2x, 2=4x, 3=8x) double as
	# the label list indices, so the cycled index is the property value.
	var msaa_btn := _make_button("", 180.0)
	var msaa_names := ["Off", "2x", "4x", "8x"]
	_row_value(msaa_btn, msaa_names[get_viewport().msaa_3d])
	msaa_btn.pressed.connect(func():
		var next: int = (int(get_viewport().msaa_3d) + 1) % msaa_names.size()
		get_viewport().msaa_3d = next as Viewport.MSAA
		_row_value(msaa_btn, msaa_names[next])
		_schedule_save())
	var msaa_reset := func():
		get_viewport().msaa_3d = _default_msaa_3d as Viewport.MSAA
		_row_value(msaa_btn, msaa_names[_default_msaa_3d])
		_schedule_save()

	var mipmap_bias := _make_slider(chunk_manager.get_mipmap_bias(), -4.0, 4.0, 0.01,
		func(v: float):
			chunk_manager.set_mipmap_bias(v)
			_schedule_save())
	mipmap_bias.get_meta("slider").editable = chunk_manager.get_mipmaps_enabled()
	var mipmap_bias_reset := func():
		mipmap_bias.get_meta("slider").value = _default_mipmap_bias
		chunk_manager.set_mipmap_bias(_default_mipmap_bias)
		_schedule_save()

	var mipmaps_btn := Button.new()
	var mipmaps_enabled: bool = chunk_manager.get_mipmaps_enabled()
	_row_value(mipmaps_btn, "On" if mipmaps_enabled else "Off")
	_style_button(mipmaps_btn, 180.0)
	mipmaps_btn.pressed.connect(func():
		var next: bool = not chunk_manager.get_mipmaps_enabled()
		chunk_manager.set_mipmaps_enabled(next)
		_row_value(mipmaps_btn, "On" if next else "Off")
		mipmap_bias.get_meta("slider").editable = next
		_schedule_save())
	var mipmaps_reset := func():
		chunk_manager.set_mipmaps_enabled(_default_mipmaps_enabled)
		_row_value(mipmaps_btn, "On" if _default_mipmaps_enabled else "Off")
		mipmap_bias.get_meta("slider").editable = _default_mipmaps_enabled
		_schedule_save()

	var textures_btn := Button.new()
	var textures_enabled: bool = chunk_manager.get_textures_enabled()
	_row_value(textures_btn, "On" if textures_enabled else "Off")
	_style_button(textures_btn, 180.0)
	textures_btn.pressed.connect(func():
		var next: bool = not chunk_manager.get_textures_enabled()
		chunk_manager.set_textures_enabled(next)
		_row_value(textures_btn, "On" if next else "Off")
		_schedule_save())
	var textures_reset := func():
		chunk_manager.set_textures_enabled(_default_textures_enabled)
		_row_value(textures_btn, "On" if _default_textures_enabled else "Off")
		_schedule_save()

	var compression_btn := Button.new()
	var compression_enabled: bool = chunk_manager.get_compression_enabled()
	_row_value(compression_btn, "On" if compression_enabled else "Off")
	_style_button(compression_btn, 180.0)
	compression_btn.pressed.connect(func():
		var next: bool = not chunk_manager.get_compression_enabled()
		chunk_manager.set_compression_enabled(next)
		_row_value(compression_btn, "On" if next else "Off")
		_schedule_save())
	var compression_reset := func():
		chunk_manager.set_compression_enabled(_default_compression_enabled)
		_row_value(compression_btn, "On" if _default_compression_enabled else "Off")
		_schedule_save()

	var codec := {
		"export": _export_render_code,
		"import": _import_render_code,
		"refresh": func():
			# An old version-1 code carries the LOD numbers this area no longer shows, so
			# the rows they changed are pulled back in step by their own area's refresh;
			# this one only has its own rows to fix.
			_row_value(fog_mode_btn, fog_mode_names[chunk_manager.get_fog_mode()])
			_row_value(msaa_btn, msaa_names[get_viewport().msaa_3d])
			_row_value(mipmaps_btn, "On" if chunk_manager.get_mipmaps_enabled() else "Off")
			mipmap_bias.get_meta("slider").editable = chunk_manager.get_mipmaps_enabled()
			mipmap_bias.get_meta("slider").value = chunk_manager.get_mipmap_bias()
			_row_value(textures_btn, "On" if chunk_manager.get_textures_enabled() else "Off")
			_row_value(compression_btn, "On" if chunk_manager.get_compression_enabled() else "Off")
			# God Rays now sits on the Sky page but still travels in the Render
			# code, so an FR import must pull that row back in step too.
			_sync_sky_visuals(),
		"hint": hint,
	}

	return [
		["Atmosphere", [
			["Fog Mode", fog_mode_btn, fog_mode_reset],
		]],
		["Quality", [
			["MSAA 3D", msaa_btn, msaa_reset],
			["Mipmaps", mipmaps_btn, mipmaps_reset],
			["Mipmap Bias", mipmap_bias, mipmap_bias_reset],
			["Textures", textures_btn, textures_reset],
			["Compression", compression_btn, compression_reset],
		]],
		["", [], codec],
		["", [["", hint, null, "span"]]],
	]

# CONTROLS page: one row per rebindable action. Clicking a binding button arms
# capture; the next key/button press replaces the action's events (Escape
# cancels). Every row gets a reset to the pristine project.godot binding.
func _build_controls_sections() -> Array:
	var rows: Array = []
	for cb in CONTROL_BINDINGS:
		var action: String = cb[0]
		var btn := _make_widget_button("", UNIT_OPTION_W + 20.0)
		_control_buttons[action] = btn
		_set_binding_label(btn, action)
		btn.pressed.connect(func(a := action, b := btn):
			_capturing_action = a
			_row_value(b, "<Press>")
			_set_controls_hint(""))
		rows.append([cb[1], btn, func(a := action): _reset_control(a)])

	# Conflict/status line, the last row of the list and empty until a capture is
	# rejected. It is a label rather than a widget, so it takes no label of its
	# own.
	var hint := _make_hint_label(_ui_scale())
	_controls_hint = hint

	# Reset All used to be a footer button; on the merged page the footer belongs
	# to the whole screen, so it is the last row of the bindings it resets.
	var reset_all := _make_widget_button("Reset All")
	reset_all.pressed.connect(_reset_all_controls)
	rows.append(["", reset_all, null])

	return [
		["Key Binds", rows],
		["", [["", hint, null, "span"]]],
	]

func _set_controls_hint(text: String) -> void:
	if _controls_hint != null:
		_set_hint_text(_controls_hint, text)

# Restore every rebindable action to its pristine project.godot binding.
func _reset_all_controls() -> void:
	_capturing_action = ""
	for cb in CONTROL_BINDINGS:
		InputMap.action_erase_events(cb[0])
		for e in _controls_defaults[cb[0]]:
			InputMap.action_add_event(cb[0], e)
		_set_binding_label(_control_buttons.get(cb[0]), cb[0])
	_schedule_save()

# A bound key is the row's value like every other option: the action's name stays
# in front and only the part after the colon changes. Also used while the row is
# armed, where the awaited input takes the value's place.
func _set_binding_label(btn: Button, action_name: String) -> void:
	if btn == null:
		return
	_row_value(btn, _binding_text(action_name))

# Human-readable label for an action's first binding (key name or mouse side).
func _binding_text(action_name: String) -> String:
	var events := InputMap.action_get_events(action_name)
	if events.is_empty():
		return "Unbound"
	return _event_label(events[0])

func _event_label(e: InputEvent) -> String:
	if e is InputEventKey:
		var code: int = e.keycode
		if code == 0:
			code = e.physical_keycode
		return OS.get_keycode_string(code)
	if e is InputEventMouseButton:
		match e.button_index:
			MOUSE_BUTTON_LEFT:
				return "Left Click"
			MOUSE_BUTTON_RIGHT:
				return "Right Click"
			MOUSE_BUTTON_MIDDLE:
				return "Middle Click"
	return "Button " + String.num_int64(e.button_index)

func _reset_control(action_name: String) -> void:
	if _capturing_action == action_name:
		_capturing_action = ""
	InputMap.action_erase_events(action_name)
	for e in _controls_defaults[action_name]:
		InputMap.action_add_event(action_name, e)
	_set_binding_label(_control_buttons.get(action_name), action_name)
	_schedule_save()

# Apply a captured event (or null to cancel) to the armed action, then refresh
# its button. Rebinding wipes the action's previous events. A conflict (the
# key/button is already bound to another action) is rejected with a hint.
func _finish_capture(new_event: InputEvent) -> void:
	var action := _capturing_action
	_capturing_action = ""
	if new_event != null and action != "":
		var other := _conflicting_action(action, new_event)
		if other != "":
			_set_controls_hint("%s is already bound to %s" % [_event_label(new_event), _friendly_action(other)])
		else:
			InputMap.action_erase_events(action)
			InputMap.action_add_event(action, new_event)
			_schedule_save()
	_set_binding_label(_control_buttons.get(action), action)

# Human-readable name of a conflicting action (from CONTROL_BINDINGS).
func _friendly_action(action_name: String) -> String:
	for cb in CONTROL_BINDINGS:
		if cb[0] == action_name:
			return cb[1]
	return action_name

# Return the name of another action whose first binding matches `new_event`'s
# key/button (physical-key aware), or "" if the binding is free.
func _conflicting_action(current_action: String, new_event: InputEvent) -> String:
	var want_label := _binding_label(new_event)
	for cb in CONTROL_BINDINGS:
		var a: String = cb[0]
		if a == current_action:
			continue
		var events := InputMap.action_get_events(a)
		if events.is_empty():
			continue
		for e in events:
			if want_label != "" and want_label == _binding_label(e):
				return a
	return ""

# Compare two events by the same identity used in _binding_text so a new key
# matches an existing binding even if the keycode/physical split differs.
func _binding_label(e: InputEvent) -> String:
	if e is InputEventKey:
		var code: int = e.keycode
		if code == 0:
			code = e.physical_keycode
		return "k:" + String.num_int64(code)
	if e is InputEventMouseButton:
		return "m:" + String.num_int64(e.button_index)
	return ""

# Consume the next key/button press while a binding is being captured, or the
# Escape key to cancel. Returns true when the event was used as a capture.
func _capture_binding(event: InputEvent) -> bool:
	if event is InputEventKey and event.pressed and not event.echo:
		if event.keycode == KEY_ESCAPE or event.physical_keycode == KEY_ESCAPE:
			_finish_capture(null)
			return true
		var ne := InputEventKey.new()
		ne.keycode = event.keycode
		ne.physical_keycode = event.physical_keycode
		if ne.keycode == 0 and ne.physical_keycode == 0:
			return true
		_finish_capture(ne)
		return true
	if event is InputEventMouseButton and event.pressed:
		var ne := InputEventMouseButton.new()
		ne.button_index = event.button_index
		_finish_capture(ne)
		return true
	return false

# Flatten an action's bindings to config strings ("k:<keycode>:<physical>",
# "m:<button_index>") so ConfigFile round-trips them across sessions.
func _serialize_action_events(action_name: String) -> Array:
	var out: Array = []
	for e in InputMap.action_get_events(action_name):
		if e is InputEventKey:
			out.append("k:%d:%d" % [e.keycode, e.physical_keycode])
		elif e is InputEventMouseButton:
			out.append("m:%d" % e.button_index)
	return out

func _apply_action_events(action_name: String, data: Array) -> void:
	InputMap.action_erase_events(action_name)
	for entry in data:
		var seg: PackedStringArray = String(entry).split(":")
		if seg[0] == "k" and seg.size() >= 3:
			var ne := InputEventKey.new()
			ne.keycode = int(seg[1]) as Key
			ne.physical_keycode = int(seg[2]) as Key
			InputMap.action_add_event(action_name, ne)
		elif seg[0] == "m" and seg.size() >= 2:
			var ne := InputEventMouseButton.new()
			ne.button_index = int(seg[1]) as MouseButton
			InputMap.action_add_event(action_name, ne)

func _build_skin_maker_page() -> Control:
	var s := _ui_scale()
	var page := Control.new()
	page.set_anchors_preset(Control.PRESET_FULL_RECT)
	page.mouse_filter = Control.MOUSE_FILTER_IGNORE

	_skin_bg = ColorRect.new()
	_skin_bg.set_anchors_preset(Control.PRESET_FULL_RECT)
	_skin_bg.mouse_filter = Control.MOUSE_FILTER_STOP
	page.add_child(_skin_bg)

	_skin_title = _make_title("SKIN MAKER")
	_skin_title.set_anchors_preset(Control.PRESET_TOP_WIDE)
	_skin_title.offset_top = 20.0 * s
	_skin_title.offset_bottom = 60.0 * s
	page.add_child(_skin_title)

	_skin_picker = ColorPicker.new()
	# PickerShapeType.VHS_CIRCLE = 2 (full colour wheel; enum symbols not
	# exposed in GDScript, so cast the int to the enum type).
	_skin_picker.picker_shape = 2 as ColorPicker.PickerShapeType
	_skin_picker.edit_alpha = false
	_skin_picker.color_modes_visible = false
	_skin_picker.hex_visible = false
	_skin_picker.color = Color.WHITE
	# The ColorPicker's content is drawn at its natural theme size (measured
	# 290x478 px) regardless of GUI scale, so size the box in fixed px large
	# enough to contain it and place the hex label below its real bottom edge.
	_skin_picker.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_skin_picker.offset_left = 20.0
	_skin_picker.offset_top = 20.0
	_skin_picker.offset_right = 360.0
	_skin_picker.offset_bottom = 20.0 + 478.0
	page.add_child(_skin_picker)

	var hex_label := Label.new()
	hex_label.text = "#FFFFFF"
	hex_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	hex_label.add_theme_font_override("font", MUNRO_FONT)
	hex_label.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	hex_label.set_anchors_preset(Control.PRESET_CENTER_TOP)
	hex_label.offset_left = -120.0
	hex_label.offset_right = 120.0
	hex_label.offset_top = 60.0 * s + 8.0
	hex_label.offset_bottom = 60.0 * s + 8.0 + UNIT_BUTTON_H * s
	_skin_picker.color_changed.connect(func(c: Color):
		hex_label.text = "#" + c.to_html(false)
		_skin_preview.set_paint_color(c))
	page.add_child(hex_label)
	_skin_hex = hex_label

	_skin_preview = (preload("res://scripts/skin_preview.gd") as GDScript).new()
	_skin_preview.name = "SkinPreview"
	_skin_preview.set_anchors_preset(Control.PRESET_CENTER)
	_skin_preview.offset_left = -200.0
	_skin_preview.offset_right = 200.0
	_skin_preview.offset_top = -220.0
	_skin_preview.offset_bottom = 220.0
	page.add_child(_skin_preview)

	var hint := Label.new()
	hint.text = "ESC to exit"
	hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
	hint.add_theme_font_override("font", MUNRO_FONT)
	hint.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	hint.set_anchors_preset(Control.PRESET_BOTTOM_LEFT)
	hint.offset_left = UNIT_MARGIN * s
	hint.offset_top = -(UNIT_MARGIN + UNIT_BUTTON_H) * s
	hint.offset_right = (UNIT_MARGIN + 190.0) * s
	hint.offset_bottom = -UNIT_MARGIN * s
	page.add_child(hint)
	_skin_hint = hint

	var toggle := Button.new()
	toggle.name = "DarkModeToggle"
	toggle.toggle_mode = true
	toggle.button_pressed = _skin_dark_mode
	toggle.add_theme_font_override("font", MUNRO_FONT)
	toggle.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	toggle.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	toggle.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	toggle.offset_right = -UNIT_MARGIN * s
	toggle.offset_top = _maker_row_top(0, s)
	toggle.offset_bottom = _maker_row_top(0, s) + UNIT_BUTTON_H * s
	toggle.pressed.connect(func():
		_skin_dark_mode = not _skin_dark_mode
		_apply_skin_palette()
		_schedule_save())
	page.add_child(toggle)
	_skin_toggle = toggle

	var uv_toggle := Button.new()
	uv_toggle.name = "UvOverlayToggle"
	uv_toggle.toggle_mode = true
	uv_toggle.add_theme_font_override("font", MUNRO_FONT)
	uv_toggle.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	uv_toggle.text = "UV OVERLAY"
	uv_toggle.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	uv_toggle.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	uv_toggle.offset_right = -UNIT_MARGIN * s
	uv_toggle.offset_top = _maker_row_top(1, s)
	uv_toggle.offset_bottom = _maker_row_top(1, s) + UNIT_BUTTON_H * s
	uv_toggle.pressed.connect(func():
		_skin_preview.set_uv_overlay(uv_toggle.button_pressed))
	page.add_child(uv_toggle)
	_skin_uv_toggle = uv_toggle

	var undo_btn := Button.new()
	undo_btn.name = "PaintUndo"
	undo_btn.text = "UNDO"
	undo_btn.disabled = true
	undo_btn.add_theme_font_override("font", MUNRO_FONT)
	undo_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	undo_btn.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	undo_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	undo_btn.offset_right = -UNIT_MARGIN * s
	undo_btn.offset_top = _maker_row_top(3, s)
	undo_btn.offset_bottom = _maker_row_top(3, s) + UNIT_BUTTON_H * s
	undo_btn.pressed.connect(func(): _skin_preview.undo_last())
	_skin_preview.paint_history_changed.connect(
		func(has_undo: bool): undo_btn.disabled = not has_undo)
	page.add_child(undo_btn)
	_skin_undo_btn = undo_btn

	var tool_btn := Button.new()
	tool_btn.name = "SkinTool"
	tool_btn.text = "DRAW"
	var tool_names := ["DRAW", "FILL", "BOX"]
	tool_btn.add_theme_font_override("font", MUNRO_FONT)
	tool_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	tool_btn.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	tool_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	tool_btn.offset_right = -UNIT_MARGIN * s
	tool_btn.offset_top = _maker_row_top(2, s)
	tool_btn.offset_bottom = _maker_row_top(2, s) + UNIT_BUTTON_H * s
	tool_btn.pressed.connect(func():
		var idx := tool_names.find(tool_btn.text)
		idx = (idx + 1) % tool_names.size()
		tool_btn.text = tool_names[idx]
		_skin_preview.set_tool(idx))
	page.add_child(tool_btn)
	_skin_tool_btn = tool_btn

	var name_edit := LineEdit.new()
	name_edit.name = "SkinName"
	name_edit.text = "myskin"
	name_edit.placeholder_text = "skin name"
	name_edit.max_length = 32
	name_edit.add_theme_font_override("font", MUNRO_FONT)
	name_edit.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	name_edit.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	name_edit.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	name_edit.offset_right = -UNIT_MARGIN * s
	name_edit.offset_top = _maker_slot(2, s) - UNIT_BUTTON_H * s
	name_edit.offset_bottom = _maker_slot(2, s)
	page.add_child(name_edit)
	_skin_name_edit = name_edit

	var save_btn := Button.new()
	save_btn.name = "SkinSave"
	save_btn.text = "SAVE"
	save_btn.add_theme_font_override("font", MUNRO_FONT)
	save_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	save_btn.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	save_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	save_btn.offset_right = -UNIT_MARGIN * s
	save_btn.offset_top = _maker_slot(1, s) - UNIT_BUTTON_H * s
	save_btn.offset_bottom = _maker_slot(1, s)
	save_btn.pressed.connect(func():
		var skin_name := _sanitize_skin_name(name_edit.text)
		DirAccess.make_dir_recursive_absolute("user://skins")
		if _skin_preview.save_skin("user://skins/" + skin_name + ".png"):
			name_edit.text = skin_name
			# Save the noise value alongside the skin so LOAD can restore it.
			_save_skin_sidecar(skin_name, _skin_noise))
	page.add_child(save_btn)
	_skin_save_btn = save_btn

	var load_btn := Button.new()
	load_btn.name = "SkinLoad"
	load_btn.text = "LOAD"
	load_btn.add_theme_font_override("font", MUNRO_FONT)
	load_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	load_btn.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	load_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	load_btn.offset_right = -UNIT_MARGIN * s
	load_btn.offset_top = _maker_slot(0, s) - UNIT_BUTTON_H * s
	load_btn.offset_bottom = _maker_slot(0, s)
	load_btn.pressed.connect(_open_skin_gallery)
	page.add_child(load_btn)
	_skin_load_btn = load_btn

	# NOISE is one row of the interface like every other: the word, then the house
	# slider with its value ON the track. It used to be three boxes in a fixed
	# 220-unit HBox - a 50-unit label (so the word floated a third of a row away
	# from the slider), a 100-unit track and the number in a label of its own past
	# the end. The label is the word's own width now, the track takes the rest,
	# and _make_slider is what draws the number over it.
	var noise_row := HBoxContainer.new()
	noise_row.name = "NoiseRow"
	noise_row.alignment = BoxContainer.ALIGNMENT_CENTER
	noise_row.add_theme_constant_override("separation", int(UNIT_GAP * s))
	noise_row.set_anchors_preset(Control.PRESET_CENTER_BOTTOM)
	noise_row.offset_left = -130.0 * s
	noise_row.offset_right = 130.0 * s
	noise_row.offset_top = -(UNIT_MARGIN + UNIT_BUTTON_H) * s
	noise_row.offset_bottom = -UNIT_MARGIN * s

	var noise_label := Label.new()
	noise_label.text = "NOISE"
	noise_label.add_theme_font_override("font", MUNRO_FONT)
	noise_label.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	noise_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER

	var noise_control := _make_slider(_skin_noise, 0.0, 100.0, 1.0, func(v: float):
		_skin_noise = v
		_skin_preview.set_noise(v)
		_schedule_save())
	noise_control.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	noise_control.size_flags_vertical = Control.SIZE_SHRINK_CENTER

	noise_row.add_child(noise_label)
	noise_row.add_child(noise_control)
	page.add_child(noise_row)
	_skin_noise_label = noise_label
	_skin_noise_slider = noise_control.get_meta("slider")
	_skin_noise_value = noise_control.get_meta("value_label")

	page.add_child(_build_skin_gallery(s))

	_apply_skin_palette()
	return page

func _build_block_maker_page() -> Control:
	var s := _ui_scale()
	var page := Control.new()
	page.set_anchors_preset(Control.PRESET_FULL_RECT)
	page.mouse_filter = Control.MOUSE_FILTER_IGNORE

	_block_bg = ColorRect.new()
	_block_bg.set_anchors_preset(Control.PRESET_FULL_RECT)
	_block_bg.mouse_filter = Control.MOUSE_FILTER_STOP
	page.add_child(_block_bg)

	_block_title = _make_title("BLOCK MAKER")
	_block_title.set_anchors_preset(Control.PRESET_TOP_WIDE)
	_block_title.offset_top = 20.0 * s
	_block_title.offset_bottom = 60.0 * s
	page.add_child(_block_title)

	_block_picker = ColorPicker.new()
	_block_picker.picker_shape = 2 as ColorPicker.PickerShapeType
	_block_picker.edit_alpha = false
	_block_picker.color_modes_visible = false
	_block_picker.hex_visible = false
	_block_picker.color = Color.WHITE
	_block_picker.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_block_picker.offset_left = 20.0
	_block_picker.offset_top = 20.0
	_block_picker.offset_right = 360.0
	_block_picker.offset_bottom = 20.0 + 478.0
	page.add_child(_block_picker)

	var hex_label := Label.new()
	hex_label.text = "#FFFFFF"
	hex_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	hex_label.add_theme_font_override("font", MUNRO_FONT)
	hex_label.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	hex_label.set_anchors_preset(Control.PRESET_CENTER_TOP)
	hex_label.offset_left = -120.0
	hex_label.offset_right = 120.0
	hex_label.offset_top = 60.0 * s + 8.0
	hex_label.offset_bottom = 60.0 * s + 8.0 + UNIT_BUTTON_H * s
	_block_picker.color_changed.connect(func(c: Color):
		hex_label.text = "#" + c.to_html(false)
		_block_color = c
		if _block_preview != null:
			_block_preview.set_color(c))
	page.add_child(hex_label)
	_block_hex = hex_label

	_block_preview = (preload("res://scripts/block_preview.gd") as GDScript).new()
	_block_preview.name = "BlockPreview"
	_block_preview.set_anchors_preset(Control.PRESET_CENTER)
	_block_preview.offset_left = -200.0
	_block_preview.offset_right = 200.0
	_block_preview.offset_top = -180.0
	_block_preview.offset_bottom = 180.0
	page.add_child(_block_preview)

	var dark_toggle := Button.new()
	dark_toggle.name = "BlockDarkModeToggle"
	dark_toggle.toggle_mode = true
	dark_toggle.button_pressed = _skin_dark_mode
	dark_toggle.text = "DARK MODE" if not _skin_dark_mode else "LIGHT MODE"
	dark_toggle.add_theme_font_override("font", MUNRO_FONT)
	dark_toggle.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	dark_toggle.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	dark_toggle.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	dark_toggle.offset_right = -UNIT_MARGIN * s
	dark_toggle.offset_top = _maker_row_top(0, s)
	dark_toggle.offset_bottom = _maker_row_top(0, s) + UNIT_BUTTON_H * s
	dark_toggle.pressed.connect(func():
		_skin_dark_mode = not _skin_dark_mode
		dark_toggle.text = "DARK MODE" if not _skin_dark_mode else "LIGHT MODE"
		_apply_block_palette()
		_schedule_save())
	page.add_child(dark_toggle)
	_block_dark_toggle = dark_toggle

	var uv_toggle := Button.new()
	uv_toggle.name = "BlockUvOverlayToggle"
	uv_toggle.toggle_mode = true
	uv_toggle.add_theme_font_override("font", MUNRO_FONT)
	uv_toggle.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	uv_toggle.text = "UV OVERLAY"
	uv_toggle.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	uv_toggle.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	uv_toggle.offset_right = -UNIT_MARGIN * s
	uv_toggle.offset_top = _maker_row_top(1, s)
	uv_toggle.offset_bottom = _maker_row_top(1, s) + UNIT_BUTTON_H * s
	uv_toggle.pressed.connect(func():
		if _block_preview != null:
			_block_preview.set_uv_overlay(uv_toggle.button_pressed))
	page.add_child(uv_toggle)
	_block_uv_toggle = uv_toggle

	var hint := Label.new()
	hint.text = "ESC to exit"
	hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
	hint.add_theme_font_override("font", MUNRO_FONT)
	hint.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	hint.set_anchors_preset(Control.PRESET_BOTTOM_LEFT)
	hint.offset_left = UNIT_MARGIN * s
	hint.offset_top = -(UNIT_MARGIN + UNIT_BUTTON_H) * s
	hint.offset_right = (UNIT_MARGIN + 190.0) * s
	hint.offset_bottom = -UNIT_MARGIN * s
	page.add_child(hint)
	_block_hint = hint

	var undo_btn := Button.new()
	undo_btn.name = "BlockUndo"
	undo_btn.text = "UNDO"
	undo_btn.disabled = true
	undo_btn.add_theme_font_override("font", MUNRO_FONT)
	undo_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	undo_btn.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	undo_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	undo_btn.offset_right = -UNIT_MARGIN * s
	undo_btn.offset_top = _maker_row_top(3, s)
	undo_btn.offset_bottom = _maker_row_top(3, s) + UNIT_BUTTON_H * s
	undo_btn.pressed.connect(func(): 
		if _block_preview != null:
			_block_preview.undo())
	_block_preview.paint_history_changed.connect(
		func(has_undo: bool): undo_btn.disabled = not has_undo)
	page.add_child(undo_btn)
	_block_undo_btn = undo_btn

	var tool_btn := Button.new()
	tool_btn.name = "BlockTool"
	tool_btn.text = "DRAW"
	var tool_names := ["DRAW", "FILL", "BOX"]
	tool_btn.add_theme_font_override("font", MUNRO_FONT)
	tool_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	tool_btn.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	tool_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	tool_btn.offset_right = -UNIT_MARGIN * s
	tool_btn.offset_top = _maker_row_top(2, s)
	tool_btn.offset_bottom = _maker_row_top(2, s) + UNIT_BUTTON_H * s
	tool_btn.pressed.connect(func():
		var idx := tool_names.find(tool_btn.text)
		idx = (idx + 1) % tool_names.size()
		tool_btn.text = tool_names[idx]
		_block_tool = tool_names[idx]
		if _block_preview != null:
			_block_preview.set_tool(_block_tool))
	page.add_child(tool_btn)
	_block_tool_btn = tool_btn

	var name_edit := LineEdit.new()
	name_edit.name = "BlockName"
	name_edit.text = "myblock"
	name_edit.placeholder_text = "block name"
	name_edit.max_length = 32
	name_edit.add_theme_font_override("font", MUNRO_FONT)
	name_edit.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	name_edit.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	name_edit.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	name_edit.offset_right = -UNIT_MARGIN * s
	name_edit.offset_top = _maker_slot(2, s) - UNIT_BUTTON_H * s
	name_edit.offset_bottom = _maker_slot(2, s)
	page.add_child(name_edit)
	_block_name_edit = name_edit

	var load_btn := Button.new()
	load_btn.name = "BlockLoad"
	load_btn.text = "LOAD"
	load_btn.add_theme_font_override("font", MUNRO_FONT)
	load_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	load_btn.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	load_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	load_btn.offset_right = -UNIT_MARGIN * s
	load_btn.offset_top = _maker_slot(0, s) - UNIT_BUTTON_H * s
	load_btn.offset_bottom = _maker_slot(0, s)
	load_btn.pressed.connect(_open_block_gallery)
	page.add_child(load_btn)
	_block_load_btn = load_btn

	var save_btn := Button.new()
	save_btn.name = "BlockSave"
	save_btn.text = "SAVE"
	save_btn.add_theme_font_override("font", MUNRO_FONT)
	save_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	save_btn.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	save_btn.offset_left = -(UNIT_BUTTON_W + UNIT_MARGIN) * s
	save_btn.offset_right = -UNIT_MARGIN * s
	save_btn.offset_top = _maker_slot(1, s) - UNIT_BUTTON_H * s
	save_btn.offset_bottom = _maker_slot(1, s)
	save_btn.pressed.connect(func():
		var block_name := _sanitize_block_name(name_edit.text)
		DirAccess.make_dir_recursive_absolute("user://blocks")
		if _block_preview != null and _block_preview.save_block("user://blocks/" + block_name + ".png"):
			name_edit.text = block_name
			# Save the noise value alongside the block so LOAD can restore it.
			_save_block_sidecar(block_name, _block_noise))
	page.add_child(save_btn)
	_block_save_btn = save_btn

	# The same row as the Skin Maker's: the word, then the house slider with the
	# value on its track (see the note there).
	var noise_row := HBoxContainer.new()
	noise_row.name = "NoiseRow"
	noise_row.alignment = BoxContainer.ALIGNMENT_CENTER
	noise_row.add_theme_constant_override("separation", int(UNIT_GAP * s))
	noise_row.set_anchors_preset(Control.PRESET_CENTER_BOTTOM)
	noise_row.offset_left = -130.0 * s
	noise_row.offset_right = 130.0 * s
	noise_row.offset_top = -(UNIT_MARGIN + UNIT_BUTTON_H) * s
	noise_row.offset_bottom = -UNIT_MARGIN * s

	var noise_label := Label.new()
	noise_label.text = "NOISE"
	noise_label.add_theme_font_override("font", MUNRO_FONT)
	noise_label.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	noise_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER

	var noise_control := _make_slider(_block_noise, 0.0, 100.0, 1.0, func(v: float):
		_block_noise = v
		if _block_preview != null and _block_preview.has_method("set_noise"):
			_block_preview.set_noise(v)
		_schedule_save())
	noise_control.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	noise_control.size_flags_vertical = Control.SIZE_SHRINK_CENTER

	noise_row.add_child(noise_label)
	noise_row.add_child(noise_control)
	page.add_child(noise_row)
	_block_noise_label = noise_label
	_block_noise_slider = noise_control.get_meta("slider")
	_block_noise_value = noise_control.get_meta("value_label")

	page.add_child(_build_block_gallery(s))

	# Style buttons to match skin maker
	var dark := _skin_dark_mode
	var fg_col := Color(1, 1, 1, 1) if dark else Color.BLACK
	for btn in [_block_undo_btn, _block_tool_btn, _block_save_btn, _block_load_btn, _block_dark_toggle, _block_uv_toggle]:
		if btn != null:
			_style_skin_button(btn, fg_col, dark)

	_apply_block_palette()
	return page

func _sanitize_block_name(raw: String) -> String:
	var cleaned := ""
	for ch in raw.strip_edges().replace(" ", "_"):
		if ch.is_valid_identifier() or ch == "-":
			cleaned += ch
	return cleaned if not cleaned.is_empty() else "myblock"

# Sidecar <name>.json holds the noise value a block was saved with, so loading
# the PNG (which has the noise baked in) also restores the matching slider.
func _save_block_sidecar(block_name: String, noise: float) -> void:
	var f := FileAccess.open("user://blocks/" + block_name + ".json", FileAccess.WRITE)
	if f == null:
		return
	f.store_string(JSON.stringify({"noise": clampf(noise, 0.0, 100.0)}))
	f.close()

func _load_block_sidecar(block_name: String) -> float:
	var path := "user://blocks/" + block_name + ".json"
	if not FileAccess.file_exists(path):
		return 0.0
	var f := FileAccess.open(path, FileAccess.READ)
	if f == null:
		return 0.0
	var json := JSON.new()
	if json.parse(f.get_as_text()) != OK:
		return 0.0
	var data: Variant = json.data
	if data is Dictionary and data.has("noise"):
		return clampf(float(data["noise"]), 0.0, 100.0)
	return 0.0

func _apply_block_palette() -> void:
	var s := _ui_scale()
	var dark := _skin_dark_mode  # Reuse skin dark mode setting
	var bg_col := Color(0.08, 0.08, 0.1) if dark else Color.WHITE
	var fg_col := Color(1, 1, 1, 1) if dark else Color.BLACK
	var hover_col := Color(0.72, 0.72, 0.72, 1) if dark else Color(0.35, 0.35, 0.35, 1)
	var hint_col := Color(0.75, 0.75, 0.75, 1) if dark else Color(0.2, 0.2, 0.2)
	
	if _block_bg:
		_block_bg.color = bg_col
	if _block_title:
		_block_title.add_theme_color_override("font_color", fg_col)
	if _block_hex:
		_block_hex.add_theme_color_override("font_color", fg_col)
	if _block_hint:
		_block_hint.add_theme_color_override("font_color", hint_col)
	if _block_picker:
		_block_picker.theme = _make_picker_theme(s, dark)
		_tint_picker_internals(_block_picker, fg_col, hover_col)
	if _block_dark_toggle:
		_block_dark_toggle.text = "LIGHT MODE" if dark else "DARK MODE"
		_style_skin_button(_block_dark_toggle, fg_col, dark)
	if _block_uv_toggle:
		_style_skin_button(_block_uv_toggle, fg_col, dark)
	if _block_noise_label:
		_block_noise_label.add_theme_color_override("font_color", hint_col)
	if _block_name_edit:
		UIArt.style_line_edit(_block_name_edit, s, fg_col, true)
		_block_name_edit.add_theme_color_override("placeholder_font_color", hint_col)
	
	# Update button colors
	for btn in [_block_undo_btn, _block_tool_btn, _block_save_btn, _block_load_btn]:
		if btn != null:
			_style_skin_button(btn, fg_col, dark)

func _sanitize_skin_name(raw: String) -> String:
	var cleaned := ""
	for ch in raw.strip_edges().replace(" ", "_"):
		if ch.is_valid_identifier() or ch == "-":
			cleaned += ch
	return cleaned if not cleaned.is_empty() else "myskin"

# Sidecar <name>.json holds the noise value a skin was saved with, so loading
# the PNG (which has the noise baked in) also restores the matching slider.
func _save_skin_sidecar(skin_name: String, noise: float) -> void:
	var f := FileAccess.open("user://skins/" + skin_name + ".json", FileAccess.WRITE)
	if f == null:
		return
	f.store_string(JSON.stringify({"noise": clampf(noise, 0.0, 100.0)}))
	f.close()

func _load_skin_sidecar(skin_name: String) -> float:
	var path := "user://skins/" + skin_name + ".json"
	if not FileAccess.file_exists(path):
		return 0.0
	var f := FileAccess.open(path, FileAccess.READ)
	if f == null:
		return 0.0
	var json := JSON.new()
	if json.parse(f.get_as_text()) != OK:
		return 0.0
	var data: Variant = json.data
	if data is Dictionary and data.has("noise"):
		return clampf(float(data["noise"]), 0.0, 100.0)
	return 0.0

func _list_saved_skins() -> Array:
	var names: Array = []
	var dir := DirAccess.open("user://skins")
	if dir == null:
		return names
	dir.list_dir_begin()
	var f := dir.get_next()
	while f != "":
		if not dir.current_is_dir() and f.ends_with(".png"):
			names.append(f.get_basename())
		f = dir.get_next()
	names.sort()
	return names

func _open_skin_gallery() -> void:
	if _skin_gallery == null:
		return
	_refresh_skin_gallery()
	_skin_gallery.visible = true
	if _skin_gallery_timer:
		_skin_gallery_timer.start()

func _close_skin_gallery() -> void:
	if _skin_gallery_timer:
		_skin_gallery_timer.stop()
	if _skin_gallery:
		_skin_gallery.visible = false

func _refresh_skin_gallery() -> void:
	if _skin_gallery_grid == null:
		return
	for c in _skin_gallery_grid.get_children():
		c.free()
	_skin_gallery_spins.clear()
	var names := _list_saved_skins()
	if names.is_empty():
		var empty_hint := Label.new()
		empty_hint.text = "No saved skins yet â€” use SAVE to create one."
		empty_hint.add_theme_font_override("font", MUNRO_FONT)
		empty_hint.add_theme_font_size_override("font_size", int(UNIT_FONT * _ui_scale()))
		empty_hint.add_theme_color_override("font_color",
			Color(0.75, 0.75, 0.75, 1) if _skin_dark_mode else Color(0.2, 0.2, 0.2))
		_skin_gallery_grid.add_child(empty_hint)
		return
	for skin_name in names:
		_skin_gallery_grid.add_child(_make_skin_card(_ui_scale(), skin_name))

func _spin_gallery_models() -> void:
	if _skin_gallery != null and _skin_gallery.is_visible_in_tree():
		for h in _skin_gallery_spins:
			if is_instance_valid(h):
				h.rotate_y(0.03)
	if _block_gallery != null and _block_gallery.is_visible_in_tree():
		for h in _block_gallery_spins:
			if is_instance_valid(h):
				h.rotate_y(0.03)

func _make_skin_card(s: float, skin_name: String) -> VBoxContainer:
	var dark := _skin_dark_mode
	var fg_col := Color(1, 1, 1, 1) if dark else Color.BLACK
	var border_col := Color(0.35, 0.35, 0.4) if dark else Color(0.55, 0.55, 0.58)
	var card_bg := Color(0.14, 0.14, 0.17) if dark else Color(0.99, 0.99, 0.99)
	var hover_col := Color(0.22, 0.24, 0.3) if dark else Color(0.84, 0.88, 0.94)

	var card := VBoxContainer.new()
	card.name = "Card_" + skin_name
	card.add_theme_constant_override("separation", int(4 * s))
	# Keep the card at its 96-wide minimum so the preview button (and with it
	# the 96x96 viewport) stays exactly square. Without this the grid stretches
	# each cell horizontally and the viewport's render gets squished into a
	# wider-than-tall rect, smearing the texture on every cube face.
	card.size_flags_horizontal = Control.SIZE_SHRINK_CENTER

	var preview_btn := Button.new()
	preview_btn.custom_minimum_size = Vector2(96 * s, 96 * s)
	preview_btn.clip_text = true
	preview_btn.tooltip_text = "Load " + skin_name
	var sb := StyleBoxFlat.new()
	sb.bg_color = card_bg
	sb.set_border_width_all(int(2 * s))
	sb.border_color = border_col
	sb.set_corner_radius_all(int(4 * s))
	var hov := sb.duplicate()
	hov.bg_color = hover_col
	var pres := sb.duplicate()
	pres.bg_color = hover_col
	pres.border_color = fg_col
	preview_btn.add_theme_stylebox_override("normal", sb)
	preview_btn.add_theme_stylebox_override("hover", hov)
	preview_btn.add_theme_stylebox_override("pressed", pres)
	preview_btn.add_theme_stylebox_override("focus", pres)
	card.add_child(preview_btn)

	var model_box := _make_gallery_model_view(s, skin_name)
	model_box.set_anchors_preset(Control.PRESET_FULL_RECT)
	model_box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	preview_btn.add_child(model_box)

	var foot := HBoxContainer.new()
	foot.add_theme_constant_override("separation", int(4 * s))
	var name_btn := Button.new()
	name_btn.text = skin_name
	name_btn.clip_text = true
	name_btn.flat = true
	name_btn.tooltip_text = "Load " + skin_name
	name_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	name_btn.add_theme_font_override("font", MUNRO_FONT)
	name_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	name_btn.add_theme_color_override("font_color", fg_col)
	name_btn.add_theme_color_override("font_hover_color", fg_col)
	name_btn.add_theme_color_override("font_pressed_color", fg_col)
	foot.add_child(name_btn)
	var del_btn := Button.new()
	del_btn.text = "X"
	del_btn.flat = true
	del_btn.custom_minimum_size = Vector2(UNIT_UNDO_W * s, 0)
	del_btn.tooltip_text = "Delete " + skin_name
	del_btn.add_theme_font_override("font", MUNRO_FONT)
	del_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	del_btn.add_theme_color_override("font_color", Color(1, 0.42, 0.42))
	del_btn.add_theme_color_override("font_hover_color", Color(1, 0.6, 0.6))
	foot.add_child(del_btn)
	card.add_child(foot)

	preview_btn.pressed.connect(func(): _load_named_skin(skin_name))
	name_btn.pressed.connect(func(): _load_named_skin(skin_name))
	del_btn.pressed.connect(func(): _delete_named_skin(skin_name))
	return card

func _make_gallery_model_view(s: float, skin_name: String) -> SubViewportContainer:
	var box := SubViewportContainer.new()
	box.stretch = true
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var vp := SubViewport.new()
	vp.transparent_bg = true
	vp.msaa_3d = Viewport.MSAA_2X
	# The container's `stretch` owns the viewport's size from here on: it gives the
	# viewport its own rect every frame, so the render is never squished into a card
	# that is not square. This line is only the size the viewport holds until it is
	# parented -- setting it again per `resized` is what Godot warns about, because a
	# stretched container's viewport size is not the caller's to set (and the two
	# writers disagreed by a frame, which is a visible stretch on every card).
	vp.size = Vector2i(int(96 * s), int(96 * s))
	box.add_child(vp)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.6, 0.6, 0.65)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.ambient_light_energy = 0.45
	var world := World3D.new()
	world.environment = env
	vp.world_3d = world
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.35
	sun.rotation_degrees = Vector3(-45, -35, 0)
	vp.add_child(sun)
	var holder := Node3D.new()
	holder.name = "SpinPivot"
	vp.add_child(holder)
	var model: Node3D = load("res://assets/models/player.glb").instantiate()
	model.scale = Vector3(0.9, 0.9, 0.9)
	holder.add_child(model)
	_apply_skin_textures(model, "user://skins/" + skin_name + ".png")
	var cam := Camera3D.new()
	cam.fov = 70.0
	var target := Vector3(0, 15, 0)
	var pitch := deg_to_rad(12.0)
	var yaw := deg_to_rad(-40.0)
	# Visible height at the target is ~1.4 * dist; 33 shows the whole ~32-block
	# model plus some margin on a 96-tall card (9.5 framed only the torso).
	var dist := 33.0
	vp.add_child(cam)
	# look_at_from_position works even before the node is inside the tree.
	cam.look_at_from_position(
		target + Vector3(
			dist * cos(pitch) * sin(yaw), dist * sin(pitch), dist * cos(pitch) * cos(yaw)),
		target, Vector3.UP)
	cam.make_current()
	_skin_gallery_spins.append(holder)
	return box

func _apply_skin_textures(model: Node3D, png_path: String) -> void:
	var img := Image.load_from_file(png_path)
	if img == null or img.is_empty():
		return
	
	# Load the noise value from the sidecar and apply it for the gallery preview
	var skin_name := png_path.get_file().get_basename()
	var noise_value := _load_skin_sidecar(skin_name)
	if noise_value > 0.0:
		# Apply noise to the image for the gallery preview
		var noise_map := _make_gallery_noise_map()
		var max_grain := 0.35
		var amount := noise_value / 100.0 * max_grain
		var out := SkinPixels.apply_gray_noise(img, noise_map, amount)
		if out != null:
			img = out
	
	var tex := ImageTexture.create_from_image(img)
	for mi in model.find_children("", "MeshInstance3D", true, false):
		var mesh := (mi as MeshInstance3D).mesh
		if mesh == null:
			continue
		for si in range(mesh.get_surface_count()):
			var mat := StandardMaterial3D.new()
			mat.albedo_texture = tex
			mat.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
			(mi as MeshInstance3D).set_surface_override_material(si, mat)

# Create a noise map for gallery previews (same seed as SkinManager for consistency)
func _make_gallery_noise_map() -> Image:
	return SkinPixels.make_noise_map(64, 20240829)

# Create a 16x16 noise map for block gallery previews (same seed as
# BlockManager for consistency).
func _make_block_noise_map() -> Image:
	return SkinPixels.make_noise_map(16, 20240829)

func _load_named_skin(skin_name: String) -> void:
	if _skin_preview == null or not is_instance_valid(_skin_preview):
		return
	if _skin_preview.load_skin("user://skins/" + skin_name + ".png"):
		_skin_name_edit.text = skin_name
		# Restore the skin's own noise value; the slider's value_changed
		# handler re-applies it against the freshly loaded image.
		var sv := _load_skin_sidecar(skin_name)
		_skin_noise_slider.value = sv
		_skin_noise_value.text = str(int(sv))
		_close_skin_gallery()
		_schedule_save()

func _delete_named_skin(skin_name: String) -> void:
	DirAccess.remove_absolute(ProjectSettings.globalize_path("user://skins/" + skin_name + ".png"))
	DirAccess.remove_absolute(ProjectSettings.globalize_path("user://skins/" + skin_name + ".json"))
	_refresh_skin_gallery()

func _build_skin_gallery(s: float) -> Control:
	var dark := _skin_dark_mode
	var fg_col := Color(1, 1, 1, 1) if dark else Color.BLACK

	var overlay := Control.new()
	overlay.name = "SkinGallery"
	overlay.set_anchors_preset(Control.PRESET_FULL_RECT)
	overlay.visible = false
	overlay.mouse_filter = Control.MOUSE_FILTER_STOP

	var dim := ColorRect.new()
	dim.color = Color(0, 0, 0, 0.55)
	dim.set_anchors_preset(Control.PRESET_FULL_RECT)
	dim.mouse_filter = Control.MOUSE_FILTER_STOP
	overlay.add_child(dim)

	# The gallery is a dialog of the interface, not of the page: the house panel
	# art, the same one the tool screens and the lab sit on.
	var panel := PanelContainer.new()
	panel.add_theme_stylebox_override("panel", UIArt.panel(s, Color.WHITE, 12.0))
	panel.set_anchors_preset(Control.PRESET_CENTER)
	panel.offset_left = -330.0 * s
	panel.offset_right = 330.0 * s
	panel.offset_top = -252.0 * s
	panel.offset_bottom = 252.0 * s
	panel.grow_horizontal = Control.GROW_DIRECTION_BOTH
	panel.grow_vertical = Control.GROW_DIRECTION_BOTH
	overlay.add_child(panel)

	var margin := MarginContainer.new()
	margin.add_theme_constant_override("margin_left", int(8 * s))
	margin.add_theme_constant_override("margin_right", int(8 * s))
	margin.add_theme_constant_override("margin_top", int(6 * s))
	margin.add_theme_constant_override("margin_bottom", int(4 * s))
	panel.add_child(margin)

	var vbox := VBoxContainer.new()
	vbox.add_theme_constant_override("separation", int(8 * s))
	margin.add_child(vbox)

	var header := HBoxContainer.new()
	header.add_theme_constant_override("separation", int(8 * s))
	var title := Label.new()
	title.text = "LOAD SKIN"
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	title.add_theme_font_override("font", MUNRO_FONT)
	title.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	title.add_theme_color_override("font_color", fg_col)
	header.add_child(title)
	var close_btn := _make_widget_button("CLOSE", UNIT_RESET_W)
	close_btn.pressed.connect(_close_skin_gallery)
	header.add_child(close_btn)
	vbox.add_child(header)

	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	vbox.add_child(scroll)

	var grid := GridContainer.new()
	grid.columns = 5
	grid.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	grid.add_theme_constant_override("h_separation", int(12 * s))
	grid.add_theme_constant_override("v_separation", int(12 * s))
	scroll.add_child(grid)

	var timer := Timer.new()
	timer.name = "GallerySpin"
	timer.wait_time = 0.016
	timer.one_shot = false
	timer.autostart = false
	timer.timeout.connect(_spin_gallery_models)
	overlay.add_child(timer)

	_skin_gallery = overlay
	_skin_gallery_grid = grid
	_skin_gallery_timer = timer
	return overlay

func _open_block_gallery() -> void:
	if _block_gallery == null:
		return
	_refresh_block_gallery()
	_block_gallery.visible = true
	if _block_gallery_timer:
		_block_gallery_timer.start()

func _close_block_gallery() -> void:
	if _block_gallery_timer:
		_block_gallery_timer.stop()
	if _block_gallery:
		_block_gallery.visible = false

func _refresh_block_gallery() -> void:
	if _block_gallery_grid == null:
		return
	for c in _block_gallery_grid.get_children():
		c.free()
	_block_gallery_spins.clear()
	var names := _list_saved_blocks()
	if names.is_empty():
		var empty_hint := Label.new()
		empty_hint.text = "No saved blocks yet â€” use SAVE to create one."
		empty_hint.add_theme_font_override("font", MUNRO_FONT)
		empty_hint.add_theme_font_size_override("font_size", int(UNIT_FONT * _ui_scale()))
		empty_hint.add_theme_color_override("font_color",
			Color(0.75, 0.75, 0.75, 1) if _skin_dark_mode else Color(0.2, 0.2, 0.2))
		_block_gallery_grid.add_child(empty_hint)
		return
	for block_name in names:
		_block_gallery_grid.add_child(_make_block_card(_ui_scale(), block_name))

func _list_saved_blocks() -> PackedStringArray:
	var dir := DirAccess.open("user://blocks")
	if dir == null:
		return []
	var names := PackedStringArray()
	dir.list_dir_begin()
	var file_name := dir.get_next()
	while file_name != "":
		if file_name.ends_with(".png"):
			names.append(file_name.get_basename())
		file_name = dir.get_next()
	dir.list_dir_end()
	names.sort()
	return names

func _make_block_card(s: float, block_name: String) -> VBoxContainer:
	var dark := _skin_dark_mode
	var fg_col := Color(1, 1, 1, 1) if dark else Color.BLACK
	var border_col := Color(0.35, 0.35, 0.4) if dark else Color(0.55, 0.55, 0.58)
	var card_bg := Color(0.14, 0.14, 0.17) if dark else Color(0.99, 0.99, 0.99)
	var hover_col := Color(0.22, 0.24, 0.3) if dark else Color(0.84, 0.88, 0.94)

	var card := VBoxContainer.new()
	card.name = "Card_" + block_name
	card.add_theme_constant_override("separation", int(4 * s))
	# Same as the skin cards: pinch the card to its 96-wide minimum so the
	# preview button stays exactly square and the viewport render can never be
	# stretched into a wider-than-tall rect (which smears the block texture).
	card.size_flags_horizontal = Control.SIZE_SHRINK_CENTER

	var preview_btn := Button.new()
	preview_btn.custom_minimum_size = Vector2(96 * s, 96 * s)
	preview_btn.clip_text = true
	preview_btn.tooltip_text = "Load " + block_name
	var sb := StyleBoxFlat.new()
	sb.bg_color = card_bg
	sb.set_border_width_all(int(2 * s))
	sb.border_color = border_col
	sb.set_corner_radius_all(int(4 * s))
	var hov := sb.duplicate()
	hov.bg_color = hover_col
	var pres := sb.duplicate()
	pres.bg_color = hover_col
	pres.border_color = fg_col
	preview_btn.add_theme_stylebox_override("normal", sb)
	preview_btn.add_theme_stylebox_override("hover", hov)
	preview_btn.add_theme_stylebox_override("pressed", pres)
	preview_btn.add_theme_stylebox_override("focus", pres)
	card.add_child(preview_btn)

	var model_box := _make_block_gallery_view(s, block_name)
	model_box.set_anchors_preset(Control.PRESET_FULL_RECT)
	model_box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	preview_btn.add_child(model_box)

	var foot := HBoxContainer.new()
	foot.add_theme_constant_override("separation", int(4 * s))
	var name_btn := Button.new()
	name_btn.text = block_name
	name_btn.clip_text = true
	name_btn.flat = true
	name_btn.tooltip_text = "Load " + block_name
	name_btn.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	name_btn.add_theme_font_override("font", MUNRO_FONT)
	name_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	name_btn.add_theme_color_override("font_color", fg_col)
	name_btn.add_theme_color_override("font_hover_color", fg_col)
	name_btn.add_theme_color_override("font_pressed_color", fg_col)
	foot.add_child(name_btn)
	var del_btn := Button.new()
	del_btn.text = "X"
	del_btn.flat = true
	del_btn.custom_minimum_size = Vector2(UNIT_UNDO_W * s, 0)
	del_btn.tooltip_text = "Delete " + block_name
	del_btn.add_theme_font_override("font", MUNRO_FONT)
	del_btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	del_btn.add_theme_color_override("font_color", Color(1, 0.42, 0.42))
	del_btn.add_theme_color_override("font_hover_color", Color(1, 0.6, 0.6))
	foot.add_child(del_btn)
	card.add_child(foot)

	preview_btn.pressed.connect(func(): _load_named_block(block_name))
	name_btn.pressed.connect(func(): _load_named_block(block_name))
	del_btn.pressed.connect(func(): _delete_named_block(block_name))
	return card

func _make_block_gallery_view(s: float, block_name: String) -> SubViewportContainer:
	var box := SubViewportContainer.new()
	box.stretch = true
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var vp := SubViewport.new()
	vp.transparent_bg = true
	vp.msaa_3d = Viewport.MSAA_2X
	# Same as the skin gallery: the stretched container sizes the viewport to its own
	# rect (a card wider than tall gets a wide render, 1:1, rather than a 96x96 one
	# squished into it), so this is only the pre-parenting size.
	vp.size = Vector2i(int(96 * s), int(96 * s))
	box.add_child(vp)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.6, 0.6, 0.65)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.ambient_light_energy = 0.45
	var world := World3D.new()
	world.environment = env
	vp.world_3d = world
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.35
	sun.rotation_degrees = Vector3(-45, -35, 0)
	vp.add_child(sun)
	var holder := Node3D.new()
	holder.name = "SpinPivot"
	vp.add_child(holder)
	var cube := MeshInstance3D.new()
	cube.mesh = _build_cube_mesh()
	# Unit mesh scaled up so the card framing matches the main preview cube.
	cube.scale = Vector3(12.0, 12.0, 12.0)
	holder.add_child(cube)
	var img := Image.load_from_file("user://blocks/" + block_name + ".png")
	if img != null and not img.is_empty():
		# Re-bake the saved noise into the preview like the skin gallery does.
		var nv := _load_block_sidecar(block_name)
		if nv > 0.0:
			var noise_map := _make_block_noise_map()
			var max_grain := 0.35
			var amount := nv / 100.0 * max_grain
			var out := SkinPixels.apply_gray_noise(img, noise_map, amount)
			if out != null:
				img = out
		var tex := ImageTexture.create_from_image(img)
		if tex != null:
			var mat := StandardMaterial3D.new()
			mat.albedo_texture = tex
			mat.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
			mat.albedo_color = Color.WHITE  # Ensure no black overlay
			mat.roughness = 1.0  # Ensure proper lighting
			cube.set_surface_override_material(0, mat)
	var cam := Camera3D.new()
	cam.fov = 70.0
	var target := Vector3.ZERO
	var pitch := deg_to_rad(12.0)
	var yaw := deg_to_rad(-40.0)
	var dist := 33.0
	vp.add_child(cam)
	cam.look_at_from_position(
		target + Vector3(
			dist * cos(pitch) * sin(yaw), dist * sin(pitch), dist * cos(pitch) * cos(yaw)),
		target, Vector3.UP)
	cam.make_current()
	_block_gallery_spins.append(holder)
	return box

func _build_cube_mesh() -> ArrayMesh:
	# Shared cube geometry (C++ ViewmodelMeshes binding): every face is built
	# with the SAME upright UV mapping (texture top = world top), so the load
	# gallery cube renders its texture exactly like the editor preview cube.
	# (The old generic builder here mapped 4 of the 6 faces with the texture
	# rotated 90 degrees, which made the pattern slant along the diagonal.)
	var data := ViewmodelMeshes.build_cube_mesh()
	if data.is_empty():
		return ArrayMesh.new()
	var arrays = []
	arrays.resize(Mesh.ARRAY_MAX)

	arrays[Mesh.ARRAY_VERTEX] = data["verts"]
	arrays[Mesh.ARRAY_TEX_UV] = data["uvs"]
	arrays[Mesh.ARRAY_NORMAL] = data["normals"]
	arrays[Mesh.ARRAY_INDEX] = data["indices"]

	var mesh = ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh

func _load_named_block(block_name: String) -> void:
	if _block_preview != null:
		_block_preview.load_block("user://blocks/" + block_name + ".png")
		_block_name_edit.text = block_name
		# Restore the block's own noise value; the slider's value_changed
		# handler re-applies it against the freshly loaded image.
		var nv := _load_block_sidecar(block_name)
		_block_noise = nv
		if _block_noise_slider != null:
			_block_noise_slider.value = nv
		if _block_noise_value != null:
			_block_noise_value.text = str(int(nv))
		if _block_preview.has_method("set_noise"):
			_block_preview.set_noise(nv)
	_close_block_gallery()
	_schedule_save()

func _delete_named_block(block_name: String) -> void:
	DirAccess.remove_absolute(ProjectSettings.globalize_path("user://blocks/" + block_name + ".png"))
	DirAccess.remove_absolute(ProjectSettings.globalize_path("user://blocks/" + block_name + ".json"))
	_refresh_block_gallery()

func _build_block_gallery(s: float) -> Control:
	var dark := _skin_dark_mode
	var fg_col := Color(1, 1, 1, 1) if dark else Color.BLACK

	var overlay := Control.new()
	overlay.name = "BlockGallery"
	overlay.set_anchors_preset(Control.PRESET_FULL_RECT)
	overlay.visible = false
	overlay.mouse_filter = Control.MOUSE_FILTER_STOP

	var dim := ColorRect.new()
	dim.color = Color(0, 0, 0, 0.55)
	dim.set_anchors_preset(Control.PRESET_FULL_RECT)
	dim.mouse_filter = Control.MOUSE_FILTER_STOP
	overlay.add_child(dim)

	# The gallery is a dialog of the interface, not of the page: the house panel
	# art, the same one the tool screens and the lab sit on.
	var panel := PanelContainer.new()
	panel.add_theme_stylebox_override("panel", UIArt.panel(s, Color.WHITE, 12.0))
	panel.set_anchors_preset(Control.PRESET_CENTER)
	panel.offset_left = -330.0 * s
	panel.offset_right = 330.0 * s
	panel.offset_top = -252.0 * s
	panel.offset_bottom = 252.0 * s
	panel.grow_horizontal = Control.GROW_DIRECTION_BOTH
	panel.grow_vertical = Control.GROW_DIRECTION_BOTH
	overlay.add_child(panel)

	var margin := MarginContainer.new()
	margin.add_theme_constant_override("margin_left", int(8 * s))
	margin.add_theme_constant_override("margin_right", int(8 * s))
	margin.add_theme_constant_override("margin_top", int(6 * s))
	margin.add_theme_constant_override("margin_bottom", int(4 * s))
	panel.add_child(margin)

	var vbox := VBoxContainer.new()
	vbox.add_theme_constant_override("separation", int(8 * s))
	margin.add_child(vbox)

	var header := HBoxContainer.new()
	header.add_theme_constant_override("separation", int(8 * s))
	var title := Label.new()
	title.text = "LOAD BLOCK"
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	title.add_theme_font_override("font", MUNRO_FONT)
	title.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	title.add_theme_color_override("font_color", fg_col)
	header.add_child(title)
	var close_btn := _make_widget_button("CLOSE", UNIT_RESET_W)
	close_btn.pressed.connect(_close_block_gallery)
	header.add_child(close_btn)
	vbox.add_child(header)

	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	vbox.add_child(scroll)

	var grid := GridContainer.new()
	grid.columns = 5
	grid.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	grid.add_theme_constant_override("h_separation", int(12 * s))
	grid.add_theme_constant_override("v_separation", int(12 * s))
	scroll.add_child(grid)

	var timer := Timer.new()
	timer.name = "BlockGallerySpin"
	timer.wait_time = 0.016
	timer.one_shot = false
	timer.autostart = false
	timer.timeout.connect(_spin_gallery_models)
	overlay.add_child(timer)

	_block_gallery = overlay
	_block_gallery_grid = grid
	_block_gallery_timer = timer
	return overlay

func _apply_skin_palette() -> void:
	var s := _ui_scale()
	var dark := _skin_dark_mode
	var bg_col := Color(0.08, 0.08, 0.1) if dark else Color.WHITE
	var fg_col := Color(1, 1, 1, 1) if dark else Color.BLACK
	var hover_col := Color(0.72, 0.72, 0.72, 1) if dark else Color(0.35, 0.35, 0.35, 1)
	var hint_col := Color(0.75, 0.75, 0.75, 1) if dark else Color(0.2, 0.2, 0.2)
	if _skin_bg:
		_skin_bg.color = bg_col
	if _skin_title:
		_skin_title.add_theme_color_override("font_color", fg_col)
	if _skin_hex:
		_skin_hex.add_theme_color_override("font_color", fg_col)
	if _skin_hint:
		_skin_hint.add_theme_color_override("font_color", hint_col)
	if _skin_noise_label:
		_skin_noise_label.add_theme_color_override("font_color", hint_col)
	# The value label is not tinted with the page: it sits on the slider's track,
	# which is the house grey in both modes, so it stays white.
	if _skin_picker:
		_skin_picker.theme = _make_picker_theme(s, dark)
		_tint_picker_internals(_skin_picker, fg_col, hover_col)
	if _skin_toggle:
		_skin_toggle.text = "LIGHT MODE" if dark else "DARK MODE"
		_style_skin_button(_skin_toggle, fg_col, dark)
	if _skin_uv_toggle:
		_style_skin_button(_skin_uv_toggle, fg_col, dark)
	if _skin_undo_btn:
		_style_skin_button(_skin_undo_btn, fg_col, dark)
	if _skin_tool_btn:
		_style_skin_button(_skin_tool_btn, fg_col, dark)
	if _skin_save_btn:
		_style_skin_button(_skin_save_btn, fg_col, dark)
	if _skin_load_btn:
		_style_skin_button(_skin_load_btn, fg_col, dark)
	if _skin_name_edit:
		_skin_name_edit.add_theme_color_override("font_color", fg_col)
		_skin_name_edit.add_theme_color_override("caret_color", fg_col)
		_skin_name_edit.add_theme_color_override("placeholder_font_color", hint_col)
		UIArt.style_line_edit(_skin_name_edit, s, fg_col, true)
		_skin_name_edit.add_theme_color_override("placeholder_font_color", hint_col)

# The maker pages' buttons wear the same art as every other screen's - the
# button.png bevel, 9-sliced - while their LABEL keeps the page's own light/dark
# ink, because the art is a neutral grey the text has to carry the contrast on.
func _style_skin_button(btn: Button, fg_col: Color, _dark: bool) -> void:
	UIArt.style_button(btn, _ui_scale(), fg_col)
	btn.add_theme_color_override("font_disabled_color",
			fg_col.lerp(Color(0.5, 0.5, 0.5), 0.6))
	# A toggle is ON or OFF, not held down: a switch that wears the pressed dim
	# just because it is on reads as a different colour from the buttons beside
	# it. The mode's own name (DARK MODE / LIGHT MODE) is what says which it is.
	if btn.toggle_mode:
		btn.add_theme_stylebox_override("pressed", UIArt.button(_ui_scale()))

func _make_picker_theme(s: float, dark: bool) -> Theme:
	var th := Theme.new()
	th.default_font = MUNRO_FONT
	th.default_font_size = int(UNIT_FONT * s)
	var fg := Color(1, 1, 1, 1) if dark else Color.BLACK
	var hover := Color(0.72, 0.72, 0.72, 1) if dark else Color(0.35, 0.35, 0.35, 1)
	# The ColorPicker's internals are C++-built (inaccessible child controls),
	# so colour lookups happen under its own "ColorPicker" theme type â€” set the
	# items there and on the fallback types too.
	for type_name in ["ColorPicker", "Label", "Button", "LineEdit"]:
		th.set_color("font_color", type_name, fg)
		th.set_color("icon_color", type_name, fg)
		for state in ["font_hover_color", "font_pressed_color", "font_focus_color",
				"icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_focus_color"]:
			var col := fg
			if state.contains("hover") or state.contains("pressed") or state.contains("focus"):
				col = hover
			th.set_color(state, type_name, col)
	var swatch := StyleBoxFlat.new()
	swatch.bg_color = Color(0.15, 0.15, 0.18) if dark else Color(1, 1, 1, 1)
	swatch.border_color = fg
	swatch.set_border_width_all(1)
	swatch.set_corner_radius_all(2)
	for state in ["normal", "hover", "pressed"]:
		th.set_stylebox(state, "Button", swatch)
	th.set_stylebox("focus", "Button", StyleBoxEmpty.new())
	return th

func _tint_picker_internals(node: Node, fg: Color, hover: Color) -> void:
	for child in node.get_children(true):
		if child is Button:
			var btn := child as Button
			btn.add_theme_color_override("font_color", fg)
			btn.add_theme_color_override("icon_color", fg)
			for state in ["font_hover_color", "font_pressed_color", "font_focus_color",
					"icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_focus_color"]:
				var col := fg
				if state.contains("hover") or state.contains("pressed") or state.contains("focus"):
					col = hover
				btn.add_theme_color_override(state, col)
		_tint_picker_internals(child, fg, hover)

# A flat fill, optionally with rounded corners. The radius is in pixels, because a
# style box draws in the interface's own pixels: the scrolling pages hand it half
# the scrollbar's width, which is a semicircle at each end.
func _flat_style(color: Color, radius := 0.0) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = color
	if radius > 0.0:
		style.set_corner_radius_all(int(round(radius)))
	return style

# -----------------------------------------------------------------------------
# The scrolling screen
#
# One shape for every options page, the way the reference screen reads: a title
# bar across the top, a bordered content box that scrolls when the options do not
# fit, option rows in two columns under section headings, and a bar of actions
# along the bottom. Rows keep the [label, control, reset] shape the pages already
# built, so a page converts by grouping its rows under headings â€” the layout, the
# sizing and the scrolling all come from here.
#
#   sections: [[heading, [row, ...], "category"?], ...]
#   actions:  [[text, Callable], ...] for the bottom bar
#
# A row can be [label, control, reset] where reset is a Callable or null, or
# [label, control, null, "span"] for something wider than one column (a preview),
# which is placed across the content box on its own. A section whose third element
# is "category" is a settings area on the merged page: brighter heading, gap
# above â€” see _build_settings_page().
# -----------------------------------------------------------------------------
func _build_scrolling_page(title_text: String, sections: Array, actions: Array,
		option_w := UNIT_OPTION_W, columns := 2, content_bg := BOX_COLOR,
		cards := false, jumps := false) -> Control:
	var u := _ui_scale()
	var page := Control.new()
	page.set_anchors_preset(Control.PRESET_FULL_RECT)
	page.mouse_filter = Control.MOUSE_FILTER_IGNORE

	# The section buttons stand in one column to the right of the pane rather than in a
	# row under the title: what they move is the pane, and beside its scrollbar they read
	# as the pane's own index instead of one more line of settings. A page with fewer
	# than two named sections asks for none - one name is not an index. The count is the
	# page's sections, so a new area is a new button and nothing here.
	var jump_names: Array = []
	if jumps:
		for section in sections:
			if String(section[0]) != "" and not (section[1] as Array).is_empty():
				jump_names.append(String(section[0]))
	if jump_names.size() < 2:
		jump_names.clear()
	# One width for the whole column, measured the way the row measured each button:
	# the longest name plus the bevel's four-texel caps and 4 units of air a side, so no
	# label clips and the six buttons make one edge.
	var jump_w := 0.0
	for jump_name in jump_names:
		var name_w := MUNRO_FONT.get_string_size(String(jump_name),
			HORIZONTAL_ALIGNMENT_LEFT, -1, int(UNIT_FONT * u)).x / u
		jump_w = maxf(jump_w, name_w + UIArt.BUTTON_CAP * 4.0)
	var jump_h := 0.0
	if not jump_names.is_empty():
		jump_h = UNIT_BUTTON_H * float(jump_names.size()) \
			+ UNIT_GAP * float(jump_names.size() - 1)
	# A page with a section column is a page long enough to be searched: the filter box
	# takes the 20-unit band between the title and the pane.
	var search_h := UNIT_BUTTON_H if not jump_names.is_empty() else 0.0
	# And it stands off the pane below it, or a field that ends where the box begins
	# reads as a lid on it.
	var search_gap := UNIT_GAP if search_h > 0.0 else 0.0

	# Only a page that actually has per-row resets pays for their column.
	var resettable := false
	for section in sections:
		for row in section[1]:
			if row.size() > 2 and row[2] != null:
				resettable = true
	var reset_w := UNIT_UNDO_W if resettable else 0.0
	var row_gap := UNIT_ROW_GAP if resettable else 0.0
	var cell_w := option_w + row_gap + reset_w
	var grid_w := cell_w * float(columns) + UNIT_COL_GAP * float(columns - 1)
	if cards:
		# A card is one column: the name, its control and that control's reset
		# across the card's width, in that order, so its width is made of those
		# three and the two gaps between them.
		columns = 1
		cell_w = UNIT_CARD_LABEL_W + UNIT_COL_GAP + option_w + row_gap + reset_w
		grid_w = cell_w
	var box_w := grid_w + UNIT_BOX_PAD * 2.0 + UNIT_SCROLLBAR_W + UNIT_BOX_PAD
	if cards:
		# Each card's own outline and padding sit inside the scroll as well, or a
		# card is wider than the column it is drawn in.
		box_w += (UNIT_BOX_PAD + UNIT_CARD_BORDER) * 2.0
	# Every section's shadow reaches UNIT_SECTION_SHADOW_BLUR past that section's
	# own edge, and a halo cut off at the box's edge stops being soft: the box is
	# that much wider than its rows on each side, and the scroll inside it is inset
	# by the same amount so the halo has somewhere to fade.
	box_w += UNIT_SECTION_SHADOW_BLUR * 2.0 + UNIT_BOX_PAD + UNIT_SCROLLBAR_W
	var bar_h := UNIT_BAR_H * u
	var footer_h := (UNIT_BUTTON_H + UNIT_MARGIN * 2.0) * u

	# No title bar or action-bar strip: the title and the footer actions stand
	# directly on the dimmed world. The bar heights below still reserve their
	# space so the content box and rows keep their positions.
	var title := Label.new()
	title.text = title_text
	title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	title.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	title.add_theme_font_override("font", MUNRO_FONT)
	title.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	title.add_theme_color_override("font_color", Color.WHITE)
	title.set_anchors_preset(Control.PRESET_TOP_WIDE)
	title.offset_bottom = bar_h
	title.mouse_filter = Control.MOUSE_FILTER_IGNORE
	# Marked so a page can find the one line of chrome it is given: a shader's
	# page pulses its title while that shader is off (see _pulse_shader_titles).
	title.set_meta("page_title", true)
	page.add_child(title)

	var action_row := HBoxContainer.new()
	action_row.set_anchors_preset(Control.PRESET_BOTTOM_WIDE)
	action_row.offset_top = -footer_h + UNIT_MARGIN * u
	action_row.offset_bottom = -UNIT_MARGIN * u
	action_row.alignment = BoxContainer.ALIGNMENT_CENTER
	action_row.add_theme_constant_override("separation", int(UNIT_COL_GAP * u))
	action_row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	for action in actions:
		var btn := _make_widget_button(String(action[0]), UNIT_BUTTON_W)
		btn.pressed.connect(action[1])
		action_row.add_child(btn)
	page.add_child(action_row)

	# --- the content box: a fixed column, centred, between the two bars
	var box := Panel.new()
	var box_style := StyleBoxFlat.new()
	box_style.bg_color = content_bg
	# A box with a visible background gets its outline; a transparent one (the
	# settings/controls/tools pages, which sit over the world) must not draw the
	# grey pixel frame.
	if content_bg.a > 0.0:
		box_style.border_color = BOX_BORDER_COLOR
		box_style.set_border_width_all(maxi(1, int(round(u))))
	box.add_theme_stylebox_override("panel", box_style)
	box.anchor_left = 0.5
	box.anchor_right = 0.5
	box.anchor_top = 0.0
	box.anchor_bottom = 1.0
	box.offset_left = -box_w * u * 0.5
	box.offset_right = box_w * u * 0.5
	box.offset_top = bar_h + (search_h + search_gap) * u \
		+ (UNIT_MARGIN - UNIT_PANE_GROW) * u
	box.offset_bottom = -(footer_h + (UNIT_MARGIN - UNIT_PANE_GROW) * u)
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	# The section shadows are children of this box, and a section scrolled or
	# faded out at the page's edge must not paint over the title above it.
	box.clip_contents = true
	page.add_child(box)

	# The pane's edge treatment: a mask node between the box and everything that scrolls.
	# It carries a vertical alpha gradient and is set to clip its children by it, so the
	# rows and their plates fade to nothing over the last UNIT_PANE_FADE of the pane rather
	# than stopping at its rectangle. It has to be a texture and not a shader: the clip mask
	# is built from the node's own pixels before its material runs, so a shader on this node
	# paints over the pane instead of masking it. The texture is made at the pane's own pixel
	# size, so the band is the same 24 px at every GUI scale and rebuilds when the window
	# changes size. Its last columns are fully opaque, because the scrollbar is not part of
	# what fades: it runs the pane's whole height, and a track dissolving at both ends read
	# as a bar that stopped short rather than as an edge going soft. The empty-search line
	# stays a child of the box: it is one line in the middle, with nothing near an edge to fade.
	var fade := TextureRect.new()
	fade.name = "PaneFade"
	fade.mouse_filter = Control.MOUSE_FILTER_IGNORE
	fade.set_anchors_preset(Control.PRESET_FULL_RECT)
	fade.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	fade.stretch_mode = TextureRect.STRETCH_SCALE
	fade.clip_children = CanvasItem.CLIP_CHILDREN_ONLY
	fade.set_meta("pane_fade", true)
	# Rebuilt only when the pane's size really changes: assigning the texture from its own
	# resize signal must not feed itself another resize. The bar's column starts where the
	# pane's right padding and the bar's own width leave off; everything right of that.
	var faded_size := [Vector2i.ZERO]
	fade.resized.connect(func() -> void:
		var pane := Vector2i(int(round(fade.size.x)), int(round(fade.size.y)))
		if pane == faded_size[0]:
			return
		faded_size[0] = pane
		var bar_from := pane.x - int(round(
			(UNIT_BOX_PAD * 2.0 + UNIT_SCROLLBAR_W + UNIT_GAP) * u))
		fade.texture = _pane_fade_texture(pane, UNIT_PANE_FADE * u, bar_from))
	box.add_child(fade)

	var shadow_pad := (UNIT_BOX_PAD + UNIT_SECTION_SHADOW_BLUR) * u
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.set_anchors_preset(Control.PRESET_FULL_RECT)
	# The scroll reaches the pane's top and bottom edge, because its own clip is what cuts
	# a row off and that has to happen where the mask has already faded it to nothing: an
	# inset scroll clips a row 28 px inside the pane, at full opacity, and the row leaves
	# with the hard bevel edge the fade was meant to remove. The air the inset used to give
	# the first section is a margin inside the scroll instead (below).
	# Sideways the bar is drawn inside the scroll's right edge and the container keeps more
	# room for it than the bar is wide, so the content is inset by the bar's own room on
	# the left and the difference on the right: that leaves the row column, not the
	# scroll's rectangle, centred in the pane.
	scroll.offset_left = (UNIT_BOX_PAD + UNIT_SECTION_SHADOW_BLUR + UNIT_SCROLLBAR_W
		+ UNIT_GAP) * u
	scroll.offset_right = -(UNIT_BOX_PAD + UNIT_SCROLLBAR_W) * u
	fade.add_child(scroll)

	var bar := scroll.get_v_scroll_bar()
	bar.custom_minimum_size = Vector2(UNIT_SCROLLBAR_W * u, 0.0)
	# The track and the grabber are pills: half the bar's width is a semicircle at
	# each end, which is what keeps a 6-unit bar from reading as a grey line drawn
	# down beside the rounded plates.
	var pill := UNIT_SCROLLBAR_W * u * 0.5
	bar.add_theme_stylebox_override("scroll", _flat_style(SCROLL_TRACK_COLOR, pill))
	var grabber := _flat_style(SCROLL_GRABBER_COLOR, pill)
	bar.add_theme_stylebox_override("grabber", grabber)
	bar.add_theme_stylebox_override("grabber_highlight", grabber)
	bar.add_theme_stylebox_override("grabber_pressed", grabber)

	# The rows' own air at the pane's edges, inside the scroll rather than by insetting it:
	# the plates' halo and the first heading keep their clearance at rest, and the scroll's
	# clip stays on the pane's edge where the fade has already finished.
	var pad := MarginContainer.new()
	pad.add_theme_constant_override("margin_top", int(shadow_pad))
	pad.add_theme_constant_override("margin_bottom", int(shadow_pad))
	scroll.add_child(pad)

	var body := VBoxContainer.new()
	body.add_theme_constant_override("separation", int(UNIT_GAP * u))
	pad.add_child(body)

	# The pane's answer to a search that matches nothing. Built with the page and
	# hidden, because a line added on a keystroke would be laid out a frame late: the
	# search field only has to toggle it (see _apply_search). It stands OVER the pane
	# rather than in the scrolled column, because it is not a section: out here the
	# plates, the button column and the scrollbar never have to know it exists.
	var empty := Label.new()
	empty.name = "SettingsSearchEmpty"
	empty.text = "No settings match"
	empty.visible = false
	empty.set_anchors_preset(Control.PRESET_FULL_RECT)
	empty.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	empty.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	empty.add_theme_font_override("font", MUNRO_FONT)
	empty.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	empty.add_theme_color_override("font_color", CARD_DESC_COLOR)
	empty.mouse_filter = Control.MOUSE_FILTER_IGNORE
	empty.set_meta("search_empty", true)
	box.add_child(empty)
	box.set_meta("search_empty_label", empty)

	# A card is one area's home on the card page: its heading, the line under it
	# and its rows, inside a border. A section that states no heading of its own (a
	# hint row, a codec) belongs to the card before it. With no cards the page is
	# the one flat list it has always been.
	var card_inner: VBoxContainer = null
	# One entry per section: the nodes that section put at the page's top level,
	# which is the rectangle its shadow follows (see _build_section_shadows).
	var shadow_spans: Array = []
	# Where each jump button scrolls to: the section's first node in the pane (its
	# heading, or a card page's card), in the order the buttons are built.
	var jump_targets: Array = []
	for section in sections:
		# The air above every section but the first: one plate's halo reaches down
		# into it and the next one's reaches up, and the gap is what keeps the two
		# from meeting. A section that brings no rows has nothing to separate.
		if not shadow_spans.is_empty() and not (section[1] as Array).is_empty():
			body.add_child(_make_section_gap(u))
		var body_start := body.get_child_count()
		# A section may mark itself a category ("category" as a third element):
		# the merged settings page uses one per settings area, so the areas break
		# the list apart instead of reading as one more group heading.
		var category: bool = section.size() > 2 and String(section[2]) == "category"
		# An area carries its export/import codec as the section's fourth element:
		# the two callables that produce and consume its code, plus the hint line
		# they report into. See _category().
		var codec: Dictionary = section[3] if section.size() > 3 else {}
		var rows: Array = section[1]
		var host: VBoxContainer = body
		if cards:
			if String(section[0]) != "":
				card_inner = _make_area_card(body, section, category, codec, grid_w, u)
				host = card_inner
			elif card_inner != null:
				host = card_inner
			elif rows.is_empty():
				continue
		elif String(section[0]) != "":
			host.add_child(_make_heading_row(section, category, codec, grid_w, u))

		var grid := GridContainer.new()
		grid.columns = columns
		grid.add_theme_constant_override("h_separation", int(UNIT_COL_GAP * u))
		grid.add_theme_constant_override("v_separation", int(UNIT_GAP * u))
		grid.custom_minimum_size = Vector2(grid_w * u, 0.0)
		grid.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
		var cells := 0
		for row in rows:
			if row.size() > 3 and String(row[3]) == "span":
				# A spanning row is its own child, so the grid it interrupts has to
				# be emitted first or the row would land after the options under it.
				if cards:
					var card_span := _make_span_row(row, grid_w, u)
					_tag_search_text(card_span, row)
					host.add_child(card_span)
					continue
				if cells > 0:
					host.add_child(grid)
					grid = GridContainer.new()
					grid.columns = columns
					grid.add_theme_constant_override("h_separation", int(UNIT_COL_GAP * u))
					grid.add_theme_constant_override("v_separation", int(UNIT_GAP * u))
					grid.custom_minimum_size = Vector2(grid_w * u, 0.0)
					grid.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
					cells = 0
				var span_row := _make_span_row(row, grid_w, u)
				_tag_search_text(span_row, row)
				host.add_child(span_row)
				continue
			if cards:
				# One row per line, its name and its control at the two ends.
				var card_row := _make_card_row(row, option_w, reset_w, row_gap, u)
				_tag_search_text(card_row, row)
				host.add_child(card_row)
			else:
				var cell := _make_row_cell(row, cell_w, reset_w, row_gap, option_w, u)
				_tag_search_text(cell, row)
				grid.add_child(cell)
				cells += 1
		if not cards and cells > 0:
			host.add_child(grid)

		# What this section left at the page's top level is its own rectangle: a
		# heading row and the grids under it, or the one card a card page built for
		# it. A section that only added rows to the card above it leaves nothing
		# here, and that card's shadow already covers its rows.
		var span: Array = []
		for i in range(body_start, body.get_child_count()):
			span.append(body.get_child(i))
		if not span.is_empty():
			shadow_spans.append(span)
		if jump_h > 0.0 and String(section[0]) != "" and not rows.is_empty() \
				and not span.is_empty():
			jump_targets.append({"title": String(section[0]), "anchor": span[0]})

	if not shadow_spans.is_empty():
		_build_section_shadows(fade, box, scroll, body, shadow_spans, u)

	var jump_col: Control = null
	if not jump_targets.is_empty():
		# The column starts at the pane's own top edge and is as tall as its buttons: a
		# rail stretched to the pane's height would be a plate around empty air below
		# the last name.
		# The pane keeps the page's centre line; the column stands in the margin to its
		# right, so the settings themselves stay where the page centres them.
		# The column's top is the pane's own: the rail reads as the pane's, not the box's,
		# so it moves with the pane when the pane's margins change.
		var top := box.offset_top
		var left := box_w * u * 0.5 + UNIT_GAP * u
		jump_col = _build_section_jumps(page, box, scroll, body, jump_targets, left, top,
			jump_w * u, jump_h * u, u)
	if search_h > 0.0:
		_build_search_bar(page, box, body, jump_col, bar_h, u)
		# The filter box is the pane's own width and stands over it: it is what the
		# player types a setting's name into, and it belongs with the pane, not the
		# title.

	return page


# The pane's edge mask: opaque through the middle, transparent at both ends, with `fade`
# pixels of ramp between. A texture rather than a shader, because CanvasItem's clip mask
# reads the node's own pixels and is built before any material on it runs. The ramp is
# made one pixel wide and then widened, which is a per-row copy instead of a per-pixel
# loop, and `bar_from` onward is filled opaque again so the scrollbar keeps its alpha.
func _pane_fade_texture(pane_px: Vector2i, fade: float, bar_from: int) -> ImageTexture:
	var img := Image.create(1, maxi(pane_px.y, 1), false, Image.FORMAT_RGBA8)
	var last := float(img.get_height() - 1)
	for y in img.get_height():
		var alpha := minf(smoothstep(0.0, fade, float(y)),
			smoothstep(0.0, fade, last - float(y)))
		img.set_pixel(0, y, Color(1.0, 1.0, 1.0, alpha))
	if pane_px.x > 1:
		img.resize(maxi(pane_px.x, 1), maxi(pane_px.y, 1), Image.INTERPOLATE_NEAREST)
	var from := clampi(bar_from, 0, img.get_width())
	if from < img.get_width():
		img.fill_rect(Rect2i(from, 0, img.get_width() - from, img.get_height()),
			Color.WHITE)
	return ImageTexture.create_from_image(img)


# The column of section buttons right of a page's pane: one button per section, in the
# page's own order, each scrolling the pane to the section it names. A page this long
# hides most of itself below the fold, and what that costs is attention rather than
# taste (74% of viewing time is in the first two screenfuls), so the column is a press
# where the alternative is a drag and a guess.
#
# The column stands beside the scrollbar rather than under the title because it moves
# the pane and not the page: six names in one vertical stack, all the same width, read
# as the pane's index instead of one more line of settings. It carries the same soft
# black plate as a section (SECTION_SHADOW_SHADER), so the buttons stand on the page
# the way the rows beside them do.
#
# The column is a child of the page rather than of the content box, like the title: the
# box clips, and this is chrome standing outside it. The plate is put in front of the
# page's box instead - behind it - so a halo reaching past the box's edge cannot wash
# the rows, which are drawn with the box.
func _build_section_jumps(page: Control, box: Panel, scroll: ScrollContainer,
		body: VBoxContainer, targets: Array, left: float, top: float,
		width: float, height: float, u: float) -> Control:
	var blur := UNIT_SECTION_SHADOW_BLUR * u
	var drop := UNIT_SECTION_SHADOW_OFFSET * u
	var shadow := ColorRect.new()
	shadow.name = "SectionJumpShadow"
	shadow.mouse_filter = Control.MOUSE_FILTER_IGNORE
	shadow.anchor_left = 0.5
	shadow.anchor_right = 0.5
	shadow.offset_left = left - blur
	shadow.offset_right = left + width + blur
	shadow.offset_top = top - blur
	shadow.offset_bottom = top + height + blur + drop
	var shadow_material := ShaderMaterial.new()
	shadow_material.shader = SECTION_SHADOW_SHADER
	shadow_material.set_shader_parameter("shadow_alpha", SECTION_SHADOW_ALPHA)
	shadow_material.set_shader_parameter("blur_px", blur)
	shadow_material.set_shader_parameter("offset_px", drop)
	shadow_material.set_shader_parameter("corner_px", UNIT_SECTION_SHADOW_CORNER * u)
	shadow_material.set_shader_parameter("panel_rect", Vector4(blur, blur, width, height))
	# The node's own size is what the shader measures in. It is known here rather than
	# left to the layout: the node enters the tree already at this size, so `resized`
	# may never fire, and the shader's 1920x1080 default would draw the plate as a hard
	# bar in the node's corner instead of a halo around the column.
	shadow_material.set_shader_parameter("rect_size",
		Vector2(width + blur * 2.0, height + blur * 2.0 + drop))
	shadow.material = shadow_material
	shadow.set_meta("section_jump_shadow", true)
	shadow.resized.connect(func() -> void:
		(shadow.material as ShaderMaterial).set_shader_parameter("rect_size", shadow.size))
	# The offsets below are the same size, so the node and its uniform agree from the
	# first frame and the connection above only has to keep them in step.
	page.add_child(shadow)
	page.move_child(shadow, box.get_index())

	var column := VBoxContainer.new()
	column.name = "SectionJumps"
	column.anchor_left = 0.5
	column.anchor_right = 0.5
	column.offset_left = left
	column.offset_right = left + width
	column.offset_top = top
	column.offset_bottom = top + height
	column.add_theme_constant_override("separation", int(UNIT_GAP * u))
	column.mouse_filter = Control.MOUSE_FILTER_IGNORE
	column.set_meta("section_jumps", true)
	# The buttons are one toggle group, so exactly one of them can be lit: the column
	# answers where you are as well as where a press takes you (see
	# _mark_active_section).
	var group := ButtonGroup.new()
	var buttons: Array = []
	var anchors: Array = []
	for target in targets:
		var label := String(target["title"])
		# Every button is the column's width, handed over in units because a button is
		# styled in units: the longest name plus the bevel's caps and the same air.
		var btn := _make_widget_button(label, width / u)
		btn.set_meta("jump_to", label)
		btn.toggle_mode = true
		btn.button_group = group
		# The lit one wears the bevel's pressed state in the sections' own heading
		# colour, so the row and the heading of the section it names agree. Both
		# held states are overridden: without hover_pressed the engine would fall
		# back to its own grey box under the pointer.
		btn.add_theme_stylebox_override("hover_pressed", btn.get_theme_stylebox("pressed"))
		btn.add_theme_color_override("font_pressed_color", HEADING_COLOR)
		btn.add_theme_color_override("font_hover_pressed_color", HEADING_COLOR)
		btn.pressed.connect(_jump_to_section.bind(scroll, target["anchor"], u))
		column.add_child(btn)
		buttons.append(btn)
		anchors.append(target["anchor"])
	column.set_meta("jump_buttons", buttons)
	column.set_meta("jump_anchors", anchors)
	column.set_meta("jump_scroll", scroll)
	page.add_child(column)

	# The lit button follows the pane, on the same signals the plates follow a
	# section (a scroll, a re-sort, a resize), coalesced into one deferred pass for
	# the same reason: a sort emits once per row.
	var pending := [false]
	var refresh := func() -> void:
		if pending[0]:
			return
		pending[0] = true
		call_deferred("_mark_active_section", column, u, pending)
	scroll.get_v_scroll_bar().value_changed.connect(func(_value: float): refresh.call())
	scroll.resized.connect(refresh)
	body.sort_children.connect(refresh)
	column.set_meta("jump_refresh", refresh)
	refresh.call()
	return column


# Light the section the pane is standing in. "In" is the section under the pane's
# top edge: the last section whose first node has passed it, which is also where a
# jump stops, so a press and a scroll leave the row saying the same thing.
#
# The first node's y is the pane's own offset (it is a child of the scrolled
# column), so this is one comparison per section and no world of its own. A button
# is only written when its state changes, because a scroll delivers a value per
# pixel and a redraw per pixel is not free.
func _mark_active_section(row: Control, u: float, pending: Array) -> void:
	pending[0] = false
	if not is_instance_valid(row):
		return
	var scroll := row.get_meta("jump_scroll", null) as ScrollContainer
	var buttons: Array = row.get_meta("jump_buttons", [])
	var anchors: Array = row.get_meta("jump_anchors", [])
	if not is_instance_valid(scroll) or buttons.is_empty():
		return
	# Measured against the pane's own top edge rather than the scroll value: the rows sit
	# a margin inside the scroll, so their local y and the scroll offset differ by it.
	var edge := scroll.get_global_rect().position.y + UNIT_SECTION_SHADOW_BLUR * u + 0.5
	var active := 0
	for i in range(mini(anchors.size(), buttons.size())):
		var anchor := anchors[i] as Control
		if anchor != null and is_instance_valid(anchor) and anchor.global_position.y <= edge:
			active = i
	for i in range(buttons.size()):
		var btn := buttons[i] as Button
		if btn == null or not is_instance_valid(btn):
			continue
		if btn.button_pressed != (i == active):
			btn.set_pressed_no_signal(i == active)


# The filter box between the title and the pane: the skin maker's naming field (a
# LineEdit on the slider's groove, the house font, a placeholder where a name would
# be), the pane's own width so it reads as the pane's control rather than the page's.
# Typing hides every row whose name does not hold the text; clearing it puts them
# back, and the plates and the lit section button refit from the signals they already
# follow.
#
func _build_search_bar(page: Control, box: Panel, body: VBoxContainer,
		jump_col: Control, top: float, u: float) -> void:
	var search := LineEdit.new()
	search.name = "SettingsSearch"
	search.placeholder_text = "Search settings"
	search.max_length = 48
	search.add_theme_font_override("font", MUNRO_FONT)
	# The page's own 8-unit label: the field is one row of it, and the box around it, not
	# a bigger line of text, is what marks it as the thing to type in.
	search.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	search.add_theme_color_override("placeholder_font_color", CARD_DESC_COLOR)
	# Centred, so the field reads as a control with one thing in it rather than a
	# left-aligned entry in a form - there is no label column beside it to start after.
	search.alignment = HORIZONTAL_ALIGNMENT_CENTER
	UIArt.style_line_edit(search, u, Color.WHITE, true)
	search.anchor_left = 0.5
	search.anchor_right = 0.5
	# A slider's row plus a sixth, so it reads as one of the page's own controls rather
	# than a lid over the pane: 172.5 units, 345 px at GUI scale 2.
	var width := UNIT_OPTION_W * 1.15
	var half := width * u * 0.5
	search.offset_left = -half
	search.offset_right = half
	search.offset_top = top
	search.offset_bottom = top + UNIT_BUTTON_H * u
	# One walk of the pane per keystroke, then the two refreshes the page already has:
	# the plates have to refit what the rows now cover, and the lit button has to be
	# read again because every section above it got shorter.
	search.text_changed.connect(func(text: String) -> void:
		_apply_search(box, body, text.strip_edges().to_lower())
		if box.has_meta("shadow_refresh"):
			(box.get_meta("shadow_refresh") as Callable).call()
		if jump_col != null and is_instance_valid(jump_col) \
				and jump_col.has_meta("jump_refresh"):
			(jump_col.get_meta("jump_refresh") as Callable).call())
	page.add_child(search)


# The whole of a keystroke: hide the rows that do not hold `needle`, then take the
# chrome that has nothing left under it, and say so when the pane is empty. The rows
# are _filter_page_rows; this is the half it cannot do alone, because a heading is a
# function of the rows below it - without it a search that matches nothing leaves six
# headings standing over an empty pane, each on its own plate.
func _apply_search(box: Panel, body: VBoxContainer, needle: String) -> void:
	_filter_page_rows(body, needle)
	# The body is one list of nodes in reading order, so a heading owns what follows it
	# until the next one, and the gap between two sections belongs to the section after
	# it. A section that states no heading of its own (a hint row, a codec) puts its rows
	# under the heading before it, and its gap goes with them.
	var groups: Array = []
	var pending: Array = []
	for child in body.get_children():
		if child.has_meta("search_empty"):
			continue
		if child.has_meta("heading") or child.has_meta("area_card"):
			var fresh := {"nodes": pending.duplicate(), "rows": _visible_search_rows(child)}
			pending.clear()
			(fresh["nodes"] as Array).append(child)
			groups.append(fresh)
			continue
		if child.has_meta("section_gap"):
			pending.append(child)
			continue
		if groups.is_empty():
			groups.append({"nodes": [], "rows": 0})
		var group: Dictionary = groups[-1]
		if not pending.is_empty():
			(group["nodes"] as Array).append_array(pending)
			pending.clear()
		group["rows"] = int(group["rows"]) + _visible_search_rows(child)
	if not pending.is_empty() and not groups.is_empty():
		(groups[-1]["nodes"] as Array).append_array(pending)
	for group in groups:
		var keep: bool = int(group["rows"]) > 0
		for node in group["nodes"]:
			(node as CanvasItem).visible = keep
	var empty := box.get_meta("search_empty_label", null) as Control
	if empty != null and is_instance_valid(empty):
		empty.visible = _visible_search_rows(body) == 0


# How many rows at or under `node` the filter is showing. A row is a node carrying
# its own name (see _tag_search_text), so a heading, a card and a whole section all
# answer the same question with one walk, and nothing counts twice.
func _visible_search_rows(node: Node) -> int:
	var shown := 0
	if node.has_meta("search_text") and (node as CanvasItem).visible:
		shown += 1
	for child in node.get_children():
		shown += _visible_search_rows(child)
	return shown


# Hide every row whose own name does not hold `needle`. A container re-sorts itself
# around what it can see, and an empty needle is the page exactly as it was built. The
# rows carry their names as meta (see _tag_search_text), so this is a walk of the pane
# and no second copy of the page's contents to drift from them.
func _filter_page_rows(node: Node, needle: String) -> void:
	if node.has_meta("search_text"):
		var hit: bool = needle == "" or String(node.get_meta("search_text")).contains(needle)
		(node as Control).visible = hit
	for child in node.get_children():
		_filter_page_rows(child, needle)


# A row's own name, lowercased, as the one thing the filter matches against: the
# label column rather than its value, because a value is what you are looking at
# once you have found the row.
func _tag_search_text(node: Control, row: Array) -> void:
	node.set_meta("search_text", String(row[0]).to_lower())


# Put a section at the top of the pane. The anchor is a child of the scrolled column,
# so where it stands on screen is the pane's top plus its offset in the content: the
# scroll value it wants is that offset taken off the current scroll. (Its local y is
# not that offset - the rows sit a margin inside the scroll.) A section's first node
# is its heading (or a card page's card), and the plate's halo reaches
# UNIT_SECTION_SHADOW_BLUR above it, so the pane stops that much short to keep the
# plate whole. Clamped at the top here, and at the bottom by the pane itself.
func _jump_to_section(scroll: ScrollContainer, anchor: Control, u: float) -> void:
	if not is_instance_valid(scroll) or not is_instance_valid(anchor):
		return
	var offset := anchor.global_position.y - scroll.global_position.y
	var top := float(scroll.scroll_vertical) + offset - UNIT_SECTION_SHADOW_BLUR * u
	# A jump that would move less than the plate's own halo is the top of the page: the
	# first section already stands inside the rows' top margin, and stopping 8 px down
	# would be a scroll that only trims the margin it was given.
	if top < UNIT_SECTION_SHADOW_BLUR * u:
		top = 0.0
	scroll.scroll_vertical = int(round(maxf(top, 0.0)))


# The space between two sections' plates, added to the page before the section it
# belongs to and to no section's span: the VBox already puts UNIT_GAP between its
# children, so this node carries the rest of the gap.
func _make_section_gap(u: float) -> Control:
	var gap := Control.new()
	gap.name = "SectionGap"
	gap.custom_minimum_size = Vector2(0.0, (UNIT_SECTION_GAP - UNIT_GAP) * u)
	gap.mouse_filter = Control.MOUSE_FILTER_IGNORE
	gap.set_meta("section_gap", true)
	return gap


# A soft plate behind each section: the inventory screen's drop shadow moved from
# behind an opaque panel to behind a block of rows. One ColorRect per section
# rather than one pass over the screen, because the shader measures the section in
# its own pixels: the node is placed at the section's rect grown by the halo, and
# the section inside it arrives as a `panel_rect` uniform. The nodes are added to
# the content box before the scroll, so every row draws over them, and the box
# clips them.
#
# The rects have to be put back after anything that moves a section - a scroll, a
# re-sort, a resize - so those signals are the whole update path. They are
# coalesced into one deferred call, because a sort emits once per row and a page is
# built row by row.
func _build_section_shadows(parent: Control, box: Panel, scroll: ScrollContainer,
		body: VBoxContainer, spans: Array, u: float) -> void:
	var entries: Array = []
	for span in spans:
		var shadow := ColorRect.new()
		shadow.name = "SectionShadow"
		shadow.mouse_filter = Control.MOUSE_FILTER_IGNORE
		shadow.visible = false
		var shadow_material := ShaderMaterial.new()
		shadow_material.shader = SECTION_SHADOW_SHADER
		shadow_material.set_shader_parameter("shadow_alpha", SECTION_SHADOW_ALPHA)
		shadow_material.set_shader_parameter("blur_px", UNIT_SECTION_SHADOW_BLUR * u)
		shadow_material.set_shader_parameter("offset_px", UNIT_SECTION_SHADOW_OFFSET * u)
		shadow_material.set_shader_parameter("corner_px", UNIT_SECTION_SHADOW_CORNER * u)
		shadow.material = shadow_material
		shadow.set_meta("section_shadow", true)
		parent.add_child(shadow)
		# The scroll is already in the mask, so a shadow appended now would paint over
		# the rows it is meant to sit behind; moving it in front of the scroll keeps the
		# page's own order too, one plate per section, top to bottom.
		parent.move_child(shadow, entries.size())
		entries.append({"shadow": shadow, "nodes": span})
	var pending := [false]
	var refresh := func() -> void:
		if pending[0]:
			return
		pending[0] = true
		call_deferred("_place_section_shadows", entries, box, pending, u)
	body.sort_children.connect(refresh)
	box.resized.connect(refresh)
	scroll.get_v_scroll_bar().value_changed.connect(func(_value: float): refresh.call())
	# A filter changes what each section covers, so the box hands its own refresh to
	# whatever built the page: the search field is built after the plates and calls
	# this rather than duplicating the placement maths.
	box.set_meta("shadow_refresh", refresh)
	refresh.call()


# Put every section's plate where that section is now, in the content box's own
# pixels. A section is the union of the nodes its span holds: a heading and its
# grids, or a card page's one card. The plate reaches `blur` past the section on the
# left, right and top, and `blur + offset` below, so the drop shadow's own offset
# is not what cuts it.
func _place_section_shadows(entries: Array, box: Panel, pending: Array, u: float) -> void:
	pending[0] = false
	if not is_instance_valid(box):
		return
	var origin := box.get_global_rect().position
	var blur := UNIT_SECTION_SHADOW_BLUR * u
	var offset := UNIT_SECTION_SHADOW_OFFSET * u
	for entry in entries:
		var rect := Rect2()
		var first := true
		for node in entry["nodes"]:
			var control := node as Control
			if control == null or not control.visible:
				continue
			var node_rect := control.get_global_rect()
			if node_rect.size.x <= 0.0 or node_rect.size.y <= 0.0:
				continue
			rect = node_rect if first else rect.merge(node_rect)
			first = false
		var shadow: ColorRect = entry["shadow"]
		if not is_instance_valid(shadow):
			continue
		if first:
			shadow.visible = false
			continue
		shadow.position = rect.position - origin - Vector2(blur, blur)
		shadow.size = Vector2(rect.size.x + blur * 2.0, rect.size.y + blur * 2.0 + offset)
		var shadow_material := shadow.material as ShaderMaterial
		shadow_material.set_shader_parameter("rect_size", shadow.size)
		shadow_material.set_shader_parameter("panel_rect",
			Vector4(blur, blur, rect.size.x, rect.size.y))
		shadow.visible = true

# An area's heading and the icons that act on the whole of it. The same row is
# the flat page's category heading and a card's title: the flat page centres it
# under the column, a card draws it across its own width with the name taking the
# room and the icons against the right edge.
#
# The heading is a row rather than a label so each area's export/import/reset can
# sit beside its title. Export and import run the area's own codec; reset replays
# each row's own reset callable, so it already works. A 24-unit row with 8-unit
# centred text puts 8 units of air above the title, and with the 4-unit VBox gap
# that reads as a clear section break.
func _make_heading_row(section: Array, category: bool, codec: Dictionary,
		grid_w: float, u: float, across := false) -> HBoxContainer:
	var heading_row := HBoxContainer.new()
	heading_row.custom_minimum_size = Vector2(grid_w * u, UNIT_HEADING_H * u)
	heading_row.size_flags_horizontal = \
		Control.SIZE_FILL if across else Control.SIZE_SHRINK_CENTER
	heading_row.add_theme_constant_override("separation", int(UNIT_ROW_GAP * u))
	heading_row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	# Marked so the filter can take a heading away with the rows under it (see
	# _apply_search): a heading is not a row and carries no name of its own.
	heading_row.set_meta("heading", true)

	var heading := Label.new()
	heading.text = String(section[0])
	heading.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
	heading.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	heading.add_theme_font_override("font", MUNRO_FONT)
	heading.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	heading.add_theme_color_override("font_color", CATEGORY_COLOR if category else HEADING_COLOR)
	heading.size_flags_horizontal = \
		Control.SIZE_EXPAND_FILL if across else Control.SIZE_SHRINK_BEGIN
	heading.mouse_filter = Control.MOUSE_FILTER_IGNORE
	heading.set_meta("is_heading", true)
	heading_row.add_child(heading)

	if category:
		# The Sky category has no code of its own: its rows travel in the
		# Advanced Rendering FAR code, so only its reset icon is shown.
		if codec.has("export") and codec.has("import"):
			var export_btn := _make_icon_button(EXPORT_TEX, UNIT_HEADING_ICON_W)
			export_btn.tooltip_text = "Export this section"
			export_btn.pressed.connect(func(): _export_section_code(codec))
			heading_row.add_child(export_btn)
			var import_btn := _make_icon_button(IMPORT_TEX, UNIT_HEADING_ICON_W)
			import_btn.tooltip_text = "Import this section"
			import_btn.pressed.connect(func(): _import_section_code(codec))
			heading_row.add_child(import_btn)
		var reset_all_btn := _make_icon_button(UNDO_TEX, UNIT_HEADING_ICON_W)
		reset_all_btn.tooltip_text = "Reset this section"
		var section_resets: Array = []
		for row in section[1]:
			if row.size() > 2 and row[2] != null:
				section_resets.append(row[2])
		if not section_resets.is_empty():
			reset_all_btn.pressed.connect(func():
				for r in section_resets:
					r.call())
		heading_row.add_child(reset_all_btn)
	return heading_row

# One area on the card page: a bordered panel holding its heading row, the line
# saying what it holds, and its rows in one column. It returns the VBox the rows
# go into and adds the card to the page itself, so the page's section loop fills a
# card and a flat column the same way.
func _make_area_card(body: VBoxContainer, section: Array, category: bool,
		codec: Dictionary, grid_w: float, u: float) -> VBoxContainer:
	var card := PanelContainer.new()
	card.add_theme_stylebox_override("panel", _card_style(u))
	card.size_flags_horizontal = Control.SIZE_FILL
	card.set_meta("area_card", true)
	var inner := VBoxContainer.new()
	inner.add_theme_constant_override("separation", int(UNIT_GAP * u))
	card.add_child(inner)
	inner.add_child(_make_heading_row(section, category, codec, grid_w, u, true))
	var blurb := String(section[4]) if section.size() > 4 else ""
	inner.add_child(_make_card_blurb(blurb, grid_w, u))
	body.add_child(card)
	return inner

# The line under a card's name: what the area is for, in one line. A card with
# nothing to say draws none of it rather than an empty row.
func _make_card_blurb(text: String, grid_w: float, u: float) -> Label:
	var blurb := Label.new()
	blurb.text = text
	blurb.visible = text != ""
	blurb.clip_text = true
	blurb.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
	blurb.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	blurb.custom_minimum_size = Vector2(grid_w * u, 0.0)
	blurb.add_theme_font_override("font", MUNRO_FONT)
	blurb.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	blurb.add_theme_color_override("font_color", CARD_DESC_COLOR)
	blurb.mouse_filter = Control.MOUSE_FILTER_IGNORE
	blurb.set_meta("card_blurb", true)
	return blurb

# A card's own surface: the content box's colour, one unit of the box's outline
# around it, and the same 4 units of padding every row already assumes.
func _card_style(u: float) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = CARD_COLOR
	style.border_color = BOX_BORDER_COLOR
	style.set_border_width_all(maxi(1, int(round(UNIT_CARD_BORDER * u))))
	style.set_content_margin_all(int(round(UNIT_BOX_PAD * u)))
	return style

# A card's row: the name on the left, its control on the right, its reset beside
# that. The name is its own label rather than text inside the control, which is
# what took a slider's value out from under its thumb: the thumb now travels a
# track holding no text at all, and the value sits in a column past its end.
func _make_card_row(row: Array, option_w: float, reset_w: float, row_gap: float,
		u: float) -> HBoxContainer:
	var cell := HBoxContainer.new()
	cell.custom_minimum_size = Vector2(
		(UNIT_CARD_LABEL_W + UNIT_COL_GAP + option_w + row_gap + reset_w) * u,
		UNIT_BUTTON_H * u)
	cell.add_theme_constant_override("separation", int(UNIT_COL_GAP * u))
	cell.mouse_filter = Control.MOUSE_FILTER_IGNORE

	var name_label := Label.new()
	name_label.text = String(row[0])
	name_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	name_label.clip_text = true
	name_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
	name_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	name_label.add_theme_font_override("font", MUNRO_FONT)
	name_label.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	name_label.add_theme_color_override("font_color", Color.WHITE)
	name_label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	name_label.set_meta("card_row_label", true)
	cell.add_child(name_label)

	var control: Control = row[1]
	control.custom_minimum_size = Vector2(option_w * u, UNIT_BUTTON_H * u)
	_split_row_control(control, String(row[0]))
	var right := HBoxContainer.new()
	right.size_flags_horizontal = Control.SIZE_SHRINK_END
	right.add_theme_constant_override("separation", int(row_gap * u))
	right.mouse_filter = Control.MOUSE_FILTER_IGNORE
	right.add_child(control)
	var reset: Variant = row[2] if row.size() > 2 else null
	if reset != null:
		var rb := _make_undo_button()
		rb.custom_minimum_size = Vector2(reset_w * u, UNIT_BUTTON_H * u)
		rb.pressed.connect(reset)
		right.add_child(rb)
	cell.add_child(right)
	return cell

# Give a row's control its value ALONE, and put a slider's value in a column of
# its own: the row's name is the label beside it, so the control holds nothing but
# what it is set to and no text can be drawn under a thumb.
func _split_row_control(control: Control, label_text: String) -> void:
	_apply_row_label(control, label_text)
	control.set_meta("row_label", "")
	_row_value(control, String(control.get_meta("row_value", "")))
	if control.has_meta("slider"):
		_split_slider_box(control)
	# A colour swatch keeps its colour and loses the caption that used to name it:
	# the row's label does that now, and text over a swatch is text over the value.
	if control.has_meta("caption_label"):
		var caption: Variant = control.get_meta("caption_label")
		if caption != null and is_instance_valid(caption):
			(caption as Label).text = ""

# A slider box as the card page draws it: the track and the value side by side, a
# unit apart. The box keeps the metas every row handler already reads (`slider`,
# `value_label`), so a setter that writes the slider still reaches it.
func _split_slider_box(box: Control) -> void:
	if not box.has_meta("slider") or not box.has_meta("value_label"):
		return
	var slider := box.get_meta("slider") as HSlider
	var value := box.get_meta("value_label") as Label
	if slider == null or value == null or not is_instance_valid(slider) \
			or not is_instance_valid(value):
		return
	var u := _ui_scale()
	# get_children() is a copy, so the box can lose its children as it is walked.
	for child in box.get_children():
		box.remove_child(child)
	var row := HBoxContainer.new()
	# The box is a plain Control, so the column inside it has to be given the box's
	# rect: a container child of a non-container would keep the width of its own
	# minimum, which is two units of track and however wide the value is.
	row.set_anchors_preset(Control.PRESET_FULL_RECT)
	row.add_theme_constant_override("separation", int(UNIT_ROW_GAP * u))
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	value.custom_minimum_size = Vector2(UNIT_CARD_VALUE_W * u, 0.0)
	value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	row.add_child(slider)
	row.add_child(value)
	box.add_child(row)

# A page's own title, the label _build_scrolling_page puts across the top.
func _page_title(page: Control) -> Label:
	for child in page.get_children():
		if child is Label and child.has_meta("page_title"):
			return child
	return null

# That row's own width, with the option on the left and its reset on the right.
func _make_row_cell(row: Array, cell_w: float, reset_w: float, row_gap: float, option_w: float,
		u: float) -> Control:
	var cell := HBoxContainer.new()
	cell.custom_minimum_size = Vector2(cell_w * u, UNIT_BUTTON_H * u)
	cell.add_theme_constant_override("separation", int(row_gap * u))
	cell.mouse_filter = Control.MOUSE_FILTER_IGNORE

	var control: Control = row[1]
	control.custom_minimum_size = Vector2(option_w * u, UNIT_BUTTON_H * u)
	# A "pair" row puts two widgets in one option column (the Shaders page gives a
	# shader its switch and the button that opens its own page): the label belongs
	# to the first of them, so the row still reads "CRT Screen: On" instead of the
	# box being handed a label it has no text to show. The pair's own widgets are
	# sized to divide the column between them.
	if row.size() > 3 and String(row[3]) == "pair":
		for child in control.get_children():
			if child is Control:
				_apply_row_label(child, String(row[0]))
				break
	else:
		_apply_row_label(control, String(row[0]))
	cell.add_child(control)

	var reset: Variant = row[2] if row.size() > 2 else null
	if reset != null:
		var rb := _make_undo_button()
		rb.custom_minimum_size = Vector2(reset_w * u, UNIT_BUTTON_H * u)
		rb.pressed.connect(reset)
		cell.add_child(rb)
	return cell

# Something that is not an option â€” a live preview â€” spanning the whole box.
func _make_span_row(row: Array, grid_w: float, u: float) -> Control:
	var holder := HBoxContainer.new()
	holder.custom_minimum_size = Vector2(grid_w * u, 0.0)
	holder.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	holder.alignment = BoxContainer.ALIGNMENT_CENTER
	holder.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var control: Control = row[1]
	if control.custom_minimum_size == Vector2.ZERO:
		control.custom_minimum_size = Vector2(UNIT_BUTTON_W * u, UNIT_BUTTON_H * u)
	holder.add_child(control)
	# A hint span row is only a status line: while its hint has no message the
	# row must take no space at all (a hidden child in a container is skipped,
	# leaving just the VBox's own gap around the surrounding rows).
	if control.has_meta("hint_label"):
		# Constrain the hint to the grid: its own minimum is 400 units wide
		# (UNIT_BUTTON_W * 2), wider than the column layout, so if it ever kept
		# that the VBox's minimum would grow and the centred rows would jump as
		# the feedback line appeared.
		control.custom_minimum_size = Vector2(grid_w, UNIT_BUTTON_H) * u
		holder.visible = control.visible
		control.visibility_changed.connect(func():
			holder.visible = control.visible)
	return holder

# Give a row its label: the widget's own text becomes "Label: value", except for
# a colour swatch, which has no value to show and is labelled by its purpose.
func _apply_row_label(control: Control, label: String) -> void:
	_row_label(control, label)
	if control is ColorPickerButton:
		control.text = label
		# ...and the caption that is actually visible over the swatch.
		var caption: Variant = control.get_meta("caption_label", null)
		if caption != null and is_instance_valid(caption):
			caption.text = label
		return
	# A slider's box is a plain Control: its value lives in a Label drawn over the
	# track, and it has no text of its own to fall back on.
	if control.has_meta("value_label"):
		_row_value(control, String(control.get_meta("row_value", "")))
		return
	_row_value(control, String(control.get_meta("row_value", control.text)))

# The import/export (and key-conflict) status line. It is a label rather than a
# row widget, so it never takes a label of its own, and it is sized to the
# content column so its text has room to be read.
func _make_hint_label(u: float) -> Label:
	var hint := Label.new()
	hint.text = ""
	hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	hint.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	hint.clip_text = true
	hint.custom_minimum_size = Vector2(UNIT_BUTTON_W * 2.0, UNIT_BUTTON_H) * u
	hint.add_theme_font_override("font", MUNRO_FONT)
	hint.add_theme_font_size_override("font_size", int(UNIT_FONT * u))
	hint.add_theme_color_override("font_color", HINT_COLOR)
	# A hint is a status line for its section's import/export feedback: it shows
	# only while it has a message. An empty hint must not reserve a whole row of
	# page height, so it starts hidden and only shows once _set_hint_text gives it
	# a message (a hidden control in the row container takes no layout space).
	hint.set_meta("hint_label", true)
	hint.visible = false
	return hint

# The only way a hint label gets its text: it sets the message and makes the
# label (and its span row) visible, and hides it again when the message clears.
func _set_hint_text(hint: Label, text: String) -> void:
	hint.text = text
	hint.visible = text != ""

# A maker page's side buttons: the top of slot `row`, counting down from the title
# band, in interface units like the rest of the menu. Four slots is what the skin
# and block makers use (mode, UV overlay, tool, undo).
func _maker_row_top(row: int, s: float) -> float:
	return (UNIT_BAR_H + UNIT_GAP + row * (UNIT_BUTTON_H + UNIT_GAP)) * s

# The bottom edge of slot `row`, counting up from the bottom margin: the maker
# pages stack their LOAD / SAVE / name field on the bottom right edge.
func _maker_slot(row: int, s: float) -> float:
	return -(UNIT_MARGIN + row * (UNIT_BUTTON_H + UNIT_GAP)) * s

# Clear a status line a few seconds after it was set, so it does not linger.
func _expire_hint(hint: Label) -> void:
	get_tree().create_timer(3.0).timeout.connect(func():
		if is_instance_valid(hint):
			_set_hint_text(hint, ""))

# A title is a label in the interface font like everything else: the reference
# screen's heading is the same size as its buttons, only centred.
func _make_title(text: String) -> Label:
	var s := _ui_scale()
	var title := Label.new()
	title.text = text
	title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	title.add_theme_font_override("font", MUNRO_FONT)
	title.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	title.add_theme_color_override("font_color", Color.WHITE)
	title.set_anchors_preset(Control.PRESET_CENTER)
	title.offset_left = -200.0 * s
	title.offset_right = 200.0 * s
	return title

func _make_button(text: String, width := UNIT_BUTTON_W) -> Button:
	var s := _ui_scale()
	var btn := _make_widget_button(text, width)
	btn.set_anchors_preset(Control.PRESET_CENTER)
	btn.offset_left = -(width / 2.0) * s
	btn.offset_right = (width / 2.0) * s
	return btn

# The same button without the centre anchors, for anything a container places:
# a container drives its children's rects, so anchors there are noise.
func _make_widget_button(text: String, width := UNIT_BUTTON_W) -> Button:
	var btn := Button.new()
	btn.text = text
	# A row is a fixed width, so a long label clips rather than pushing the
	# column out of line.
	btn.clip_text = true
	_style_button(btn, width)
	return btn

func _style_button(btn: Button, width: float):
	var s := _ui_scale()
	btn.add_theme_font_override("font", MUNRO_FONT)
	btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	btn.add_theme_color_override("font_color", Color.WHITE)
	btn.add_theme_color_override("font_hover_color", Color.WHITE)
	btn.add_theme_color_override("font_pressed_color", Color.WHITE)
	# 9-sliced, because a row is not always the art's own 200 units wide: the
	# 60- and 180-unit widgets and UNIT_OPTION_W + 20 would otherwise squeeze the
	# bevel to a fraction of its size while the row stays 20 units tall.
	var normal := UIArt.nine_slice(BUTTON_TEX, UIArt.BUTTON_CAP, s)
	var hover := UIArt.nine_slice(BUTTON_TEX, UIArt.BUTTON_CAP, s, Color(1.2, 1.2, 1.2))
	var pressed := UIArt.nine_slice(BUTTON_TEX, UIArt.BUTTON_CAP, s, Color(0.75, 0.75, 0.75))
	btn.add_theme_stylebox_override("normal", normal)
	btn.add_theme_stylebox_override("hover", hover)
	btn.add_theme_stylebox_override("pressed", pressed)
	btn.add_theme_stylebox_override("focus", normal)
	# A row is a fixed width, so a long label clips instead of pushing the column
	# out of line. Set for every styled button, not just the ones made here.
	btn.clip_text = true
	btn.custom_minimum_size = Vector2(width, UNIT_BUTTON_H) * s

# A row's reset as the square undo icon. It is its own stylebox rather than the
# stretched BUTTON_TEX because the icon is 1:1: UNIT_UNDO_W is UNIT_BUTTON_H, so
# the button â€” and the texture stretched onto it â€” stays square at every scale.
func _make_undo_button() -> Button:
	return _make_icon_button(UNDO_TEX)

# A square icon button: the texture stretched onto a `width` (== height) square,
# so the icon stays 1:1 at every GUI scale. The heading icons pass a smaller
# width (half) and shrink vertically so the HBox does not stretch them back.
func _make_icon_button(tex: Texture2D, width := UNIT_UNDO_W) -> Button:
	var btn := Button.new()
	btn.text = ""
	btn.set_meta("icon_w", width)
	_style_icon_button(btn, tex, width)
	return btn

func _style_icon_button(btn: Button, tex: Texture2D, width := UNIT_UNDO_W):
	var s := _ui_scale()
	btn.add_theme_font_override("font", MUNRO_FONT)
	btn.add_theme_font_size_override("font_size", int(UNIT_FONT * s))
	btn.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	var normal := StyleBoxTexture.new()
	normal.texture = tex
	var hover := StyleBoxTexture.new()
	hover.texture = tex
	hover.modulate_color = Color(1.2, 1.2, 1.2)
	var pressed := StyleBoxTexture.new()
	pressed.texture = tex
	pressed.modulate_color = Color(0.75, 0.75, 0.75)
	btn.add_theme_stylebox_override("normal", normal)
	btn.add_theme_stylebox_override("hover", hover)
	btn.add_theme_stylebox_override("pressed", pressed)
	btn.add_theme_stylebox_override("focus", normal)
	btn.custom_minimum_size = Vector2(width, width) * s

# -----------------------------------------------------------------------------
# "Label: value" inside the widget
#
# Every option row carries its own label the way the reference screen does, so a
# row is one widget rather than a widget plus a separate caption above it. The
# label lives in metadata, which lets the handlers that already update a widget's
# value keep doing exactly that: they call _row_value(widget, value) and never
# have to know the prefix.
# -----------------------------------------------------------------------------
func _row_label(control: Control, text: String) -> void:
	control.set_meta("row_label", text)


func _row_value(control: Control, value: String) -> void:
	control.set_meta("row_value", value)
	var text := value
	var label := String(control.get_meta("row_label", ""))
	if label != "":
		text = label + ": " + value
	if control.has_meta("value_label"):
		# A slider box shows its value in a Label drawn over the track.
		var target: Label = control.get_meta("value_label")
		if target != null and is_instance_valid(target):
			target.text = text
	else:
		control.text = text

# Crosshair export/import (CS-style codes)
func _export_crosshair_code() -> String:
	if not crosshair_node:
		return ""
	
	# Pack data into bytes for compact encoding
	var data := PackedByteArray()
	
	# Version byte (1)
	data.append(1)
	
	# Pack booleans into first byte (7 bits)
	var bool_byte := 0
	bool_byte |= (1 if crosshair_node.cross_enabled else 0) << 0
	bool_byte |= (1 if crosshair_node.top_line_enabled else 0) << 1
	bool_byte |= (1 if crosshair_node.cross_contrast else 0) << 2
	bool_byte |= (1 if crosshair_node.dot_enabled else 0) << 3
	bool_byte |= (1 if crosshair_node.dot_contrast else 0) << 4
	bool_byte |= (1 if crosshair_node.cross_dot_collision else 0) << 5
	data.append(bool_byte)
	
	# Floats packed as uint16 (scaled)
	data.append_array(_pack_float16(crosshair_node.cross_length, 0.0, 40.0, 100.0))
	data.append_array(_pack_float16(crosshair_node.cross_thickness, 0.0, 10.0, 100.0))
	data.append_array(_pack_float16(crosshair_node.cross_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(crosshair_node.cross_spacing, 0.0, 10.0, 100.0))
	data.append_array(_pack_float16(crosshair_node.cross_rotation, 0.0, 360.0, 10.0))
	data.append_array(_pack_float16(crosshair_node.dot_size, 0.0, 40.0, 100.0))
	data.append_array(_pack_float16(crosshair_node.dot_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(crosshair_node.dot_rotation, 0.0, 45.0, 10.0))
	
	# Colors as 32-bit RGBA
	data.append_array(_pack_color32(crosshair_node.cross_color))
	data.append_array(_pack_color32(crosshair_node.dot_color))
	
	# Base32 encode (more compact than hex, no overflow issues)
	var b32 := _base32_encode(data)
	return _format_cs_code("FC", b32)

func _import_crosshair_code(code: String) -> bool:
	if not crosshair_node:
		return false
	
	# Parse CS-style format
	var parts := code.split("-")
	if parts.size() < 2 or not parts[0].begins_with("FC"):
		return false
	
	# Convert base32 back to bytes (skip the prefix)
	var b32 := "".join(parts.slice(1))
	var data := _base32_decode(b32)
	
	if data.size() < 26:  # version(1) + bool(1) + 8*float16(16) + 2*color32(8) = 26 bytes
		return false
	
	var version := data[0]
	if version != 1:
		return false
	
	var idx := 1
	
	# Unpack booleans
	var bool_byte := data[idx]; idx += 1
	crosshair_node.cross_enabled = (bool_byte & (1 << 0)) != 0
	crosshair_node.top_line_enabled = (bool_byte & (1 << 1)) != 0
	crosshair_node.cross_contrast = (bool_byte & (1 << 2)) != 0
	crosshair_node.dot_enabled = (bool_byte & (1 << 3)) != 0
	crosshair_node.dot_contrast = (bool_byte & (1 << 4)) != 0
	crosshair_node.cross_dot_collision = (bool_byte & (1 << 5)) != 0
	
	# Unpack floats
	crosshair_node.cross_length = _unpack_float16(data, idx, 0.0, 40.0, 100.0); idx += 2
	crosshair_node.cross_thickness = _unpack_float16(data, idx, 0.0, 10.0, 100.0); idx += 2
	crosshair_node.cross_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	crosshair_node.cross_spacing = _unpack_float16(data, idx, 0.0, 10.0, 100.0); idx += 2
	crosshair_node.cross_rotation = _unpack_float16(data, idx, 0.0, 360.0, 10.0); idx += 2
	crosshair_node.dot_size = _unpack_float16(data, idx, 0.0, 40.0, 100.0); idx += 2
	crosshair_node.dot_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	crosshair_node.dot_rotation = _unpack_float16(data, idx, 0.0, 45.0, 10.0); idx += 2
	
	# Unpack colors
	crosshair_node.cross_color = _unpack_color32(data, idx); idx += 4
	crosshair_node.dot_color = _unpack_color32(data, idx); idx += 4
	
	_schedule_save()
	return true

# Block outline export/import (CS-style codes)
func _export_block_outline_code() -> String:
	if not block_outline_node:
		return ""
	
	# Pack data into bytes for compact encoding
	var data := PackedByteArray()
	
	# Version byte (1)
	data.append(1)
	
	# Pack booleans into first byte (6 bits)
	var bool_byte := 0
	bool_byte |= (1 if block_outline_node.outline_enabled else 0) << 0
	bool_byte |= (1 if block_outline_node.outline_pulse_enabled else 0) << 1
	bool_byte |= (1 if block_outline_node.fill_enabled else 0) << 2
	bool_byte |= (1 if block_outline_node.fill_pulse_enabled else 0) << 3
	data.append(bool_byte)
	
	# Floats packed as uint16 (scaled)
	data.append_array(_pack_float16(block_outline_node.outline_thickness, 0.0, 0.99, 100.0))
	data.append_array(_pack_float16(block_outline_node.outline_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(block_outline_node.outline_pulse_speed, 0.5, 10.0, 10.0))
	data.append_array(_pack_float16(block_outline_node.outline_pulse_min_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(block_outline_node.outline_pulse_max_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(block_outline_node.fill_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(block_outline_node.fill_pulse_speed, 0.5, 10.0, 10.0))
	data.append_array(_pack_float16(block_outline_node.fill_pulse_min_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(block_outline_node.fill_pulse_max_opacity, 0.0, 1.0, 100.0))
	data.append_array(_pack_float16(block_outline_node.reach_distance, 0.0, 10.0, 10.0))
	
	# Colors as 32-bit RGBA
	data.append_array(_pack_color32(block_outline_node.outline_color))
	data.append_array(_pack_color32(block_outline_node.fill_color))
	
	# Base32 encode (more compact than hex, no overflow issues)
	var b32 := _base32_encode(data)
	return _format_cs_code("FO", b32)

func _import_block_outline_code(code: String) -> bool:
	if not block_outline_node:
		return false
	
	# Parse CS-style format
	var parts := code.split("-")
	if parts.size() < 2 or not parts[0].begins_with("FO"):
		return false
	
	# Convert base32 back to bytes (skip the prefix)
	var b32 := "".join(parts.slice(1))
	var data := _base32_decode(b32)
	
	if data.size() < 30:  # version(1) + bool(1) + 10*float16(20) + 2*color32(8) = 30 bytes
		return false
	
	var version := data[0]
	if version != 1:
		return false
	
	var idx := 1
	
	# Unpack booleans
	var bool_byte := data[idx]; idx += 1
	block_outline_node.outline_enabled = (bool_byte & (1 << 0)) != 0
	block_outline_node.outline_pulse_enabled = (bool_byte & (1 << 1)) != 0
	block_outline_node.fill_enabled = (bool_byte & (1 << 2)) != 0
	block_outline_node.fill_pulse_enabled = (bool_byte & (1 << 3)) != 0
	
	# Unpack floats
	block_outline_node.outline_thickness = _unpack_float16(data, idx, 0.0, 0.99, 100.0); idx += 2
	block_outline_node.outline_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	block_outline_node.outline_pulse_speed = _unpack_float16(data, idx, 0.5, 10.0, 10.0); idx += 2
	block_outline_node.outline_pulse_min_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	block_outline_node.outline_pulse_max_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	block_outline_node.fill_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	block_outline_node.fill_pulse_speed = _unpack_float16(data, idx, 0.5, 10.0, 10.0); idx += 2
	block_outline_node.fill_pulse_min_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	block_outline_node.fill_pulse_max_opacity = _unpack_float16(data, idx, 0.0, 1.0, 100.0); idx += 2
	block_outline_node.reach_distance = _unpack_float16(data, idx, 0.0, 10.0, 10.0); idx += 2
	
	# Unpack colors
	block_outline_node.outline_color = _unpack_color32(data, idx); idx += 4
	block_outline_node.fill_color = _unpack_color32(data, idx); idx += 4
	
	_schedule_save()
	return true

# -----------------------------------------------------------------------------
# Section codes
#
# Every area on the settings page exports and imports the same way: one compact
# string of a version byte, that area's settings packed as tightly as their
# ranges allow, base32-encoded and dashed in fives. The prefix names the area the
# code belongs to, so a code can only be dropped on the section that made it.
# The two node-backed areas (crosshair, block outline) keep their packers above;
# these cover the areas whose values live on the manager and on this script.
# -----------------------------------------------------------------------------

# The icons beside a category's title. Export writes that area's code to the
# clipboard; import reads one back, applies it and lets the area resync its own
# widgets, so an imported code shows up in the rows immediately.
func _export_section_code(codec: Dictionary) -> void:
	var code := ""
	if codec.has("export"):
		code = String(codec["export"].call())
	if code == "":
		_section_message(codec, "Export failed")
		return
	DisplayServer.clipboard_set(code)
	_section_message(codec, "Code copied to clipboard!")

func _import_section_code(codec: Dictionary) -> void:
	var clipboard := DisplayServer.clipboard_get().strip_edges()
	if clipboard == "":
		_section_message(codec, "Clipboard is empty")
		return
	if not codec.has("import") or not bool(codec["import"].call(clipboard)):
		_section_message(codec, "Invalid code format")
		return
	if codec.has("refresh"):
		codec["refresh"].call()
	_section_message(codec, "Code imported successfully!")

func _section_message(codec: Dictionary, text: String) -> void:
	var hint: Label = codec.get("hint")
	if hint == null or not is_instance_valid(hint):
		return
	_set_hint_text(hint, text)
	_expire_hint(hint)

# A section code is a version byte, that area's bytes, then base32. This checks
# the prefix names the area it is being dropped on and that the payload arrived
# whole, and hands the bytes back for the area to read.
func _decode_section_code(code: String, prefix: String, payload_size: int,
		max_version := 1) -> PackedByteArray:
	var parts := code.strip_edges().split("-")
	if parts.size() < 2 or String(parts[0]).to_upper() != prefix:
		return PackedByteArray()
	var data := _base32_decode("".join(parts.slice(1)))
	if data.size() < payload_size + 1 or data[0] < 1 or data[0] > max_version:
		return PackedByteArray()
	return data

# General: GUI scale, render distance, FPS cap.
func _export_general_code() -> String:
	var data := PackedByteArray()
	data.append(1)
	data.append(clampi(int(round(UIScale.value)), 1, 4))
	data.append(clampi(chunk_manager.get_render_distance(), 2, 64))
	data.append_array(_pack_float16(float(_fps_cap), 0.0, 300.0, 1.0))
	return _format_cs_code("FG", _base32_encode(data))

func _import_general_code(code: String) -> bool:
	var data := _decode_section_code(code, "FG", 4)
	if data.is_empty():
		return false
	UIScale.set_scale(float(clampi(data[1], 1, 4)))
	chunk_manager.set_render_distance(clampi(data[2], 2, 64))
	_fps_cap = clampi(int(round(_unpack_float16(data, 3, 0.0, 300.0, 1.0))), 0, 300)
	Engine.max_fps = _fps_cap
	_schedule_save()
	return true

# Advanced rendering: the sky, light and image settings.
func _export_lighting_code() -> String:
	var data := PackedByteArray()
	data.append(1)
	# One flags byte for the switches, so the next one costs no format change.
	var flags := 0
	flags |= (1 if chunk_manager.get_smooth_lighting() else 0) << 0
	# Bit 1 is unused: it was the retired sky tint. The byte stays a byte wide so
	# old codes with that bit set or clear still import unchanged.
	data.append(flags)
	# Two bytes where the day's length used to be: written and read for nothing now, but
	# kept in the payload so a code written before the change still lines up -- the same
	# reason the flags byte keeps its retired bit.
	data.append(0)
	data.append(0)
	data.append_array(_pack_color32(chunk_manager.get_day_sky_color()))
	data.append_array(_pack_color32(chunk_manager.get_night_sky_color()))
	data.append_array(_pack_color32(chunk_manager.get_ao_color()))
	data.append_array(_pack_float16(chunk_manager.get_ao_strength(), 0.0, 2.0, 100.0))
	data.append_array(_pack_color32(chunk_manager.get_darkness_color()))
	data.append_array(_pack_float16(chunk_manager.get_contrast(), 0.0, 2.0, 100.0))
	data.append_array(_pack_float16(chunk_manager.get_saturation(), 0.0, 2.0, 100.0))
	# Appended in version 1: a code without these colours still imports and
	# leaves each horizon at its current value, so old FAR codes remain valid.
	data.append_array(_pack_color32(chunk_manager.get_day_horizon_color()))
	data.append_array(_pack_color32(chunk_manager.get_night_horizon_color()))
	# Appended after the horizons so a code written before the zenith settings
	# existed still imports and leaves both zenith colours at their current value.
	data.append_array(_pack_color32(chunk_manager.get_day_zenith_color()))
	data.append_array(_pack_color32(chunk_manager.get_night_zenith_color()))
	data.append_array(_pack_color32(_cloud_day_color()))
	data.append_array(_pack_color32(_cloud_night_color()))
	data.append(clampi(_cloud_layers_value(), 0, 3))
	data.append_array(_pack_float16(_cloud_spacing_value(), 16.0, 512.0, 16.0))
	# Appended when the LOD ladder and the far field moved onto this area: the rows and
	# the code they travel in now name the same things. A code written before the move
	# ends at the cloud spacing and is shorter, so its import leaves these alone.
	data.append(clampi(chunk_manager.get_lod_distance(), 0, 64))
	data.append(clampi(chunk_manager.get_far_lod_distance(), 0, 64))
	data.append_array(_pack_float16(chunk_manager.get_lod_detail_level(), 0.125, 1.0, 1000.0))
	data.append_array(_pack_float16(chunk_manager.get_far_lod_detail_level(), 0.125, 1.0, 1000.0))
	data.append(clampi(chunk_manager.get_lod_grid_spacing(), 8, 128))
	data.append(clampi(chunk_manager.get_lod_grid_outer_rings(), 0, 100))
	data.append(1 if chunk_manager.get_lod_grid_enabled() else 0)
	return _format_cs_code("FAR", _base32_encode(data))

func _import_lighting_code(code: String) -> bool:
	var data := _decode_section_code(code, "FAR", 25)
	if data.is_empty():
		return false
	var flags := data[1]
	var idx := 2
	# The day-length bytes: stepped over, never applied (see _export_lighting_code).
	idx += 2
	chunk_manager.set_day_sky_color(_unpack_color32(data, idx)); idx += 4
	chunk_manager.set_night_sky_color(_unpack_color32(data, idx)); idx += 4
	chunk_manager.set_ao_color(_unpack_color32(data, idx)); idx += 4
	chunk_manager.set_ao_strength(_unpack_float16(data, idx, 0.0, 2.0, 100.0)); idx += 2
	chunk_manager.set_darkness_color(_unpack_color32(data, idx)); idx += 4
	chunk_manager.set_contrast(_unpack_float16(data, idx, 0.0, 2.0, 100.0)); idx += 2
	chunk_manager.set_saturation(_unpack_float16(data, idx, 0.0, 2.0, 100.0)); idx += 2
	if data.size() >= 30:
		chunk_manager.set_day_horizon_color(_unpack_color32(data, idx)); idx += 4
	if data.size() >= 34:
		chunk_manager.set_night_horizon_color(_unpack_color32(data, idx)); idx += 4
	if data.size() >= 38:
		chunk_manager.set_day_zenith_color(_unpack_color32(data, idx)); idx += 4
	if data.size() >= 42:
		chunk_manager.set_night_zenith_color(_unpack_color32(data, idx)); idx += 4
	if data.size() >= 46:
		_set_cloud_day_color(_unpack_color32(data, idx)); idx += 4
	if data.size() >= 50:
		_set_cloud_night_color(_unpack_color32(data, idx)); idx += 4
	if data.size() >= 51:
		_set_cloud_layers(data[idx]); idx += 1
	if data.size() >= 53:
		_set_cloud_layer_spacing(_unpack_float16(data, idx, 16.0, 512.0, 16.0)); idx += 2
	# The LOD block appended with the rows' move, nine bytes past the cloud spacing. A
	# code written before it ended there, and `idx` says where this one ended, so an old
	# code leaves these alone instead of zeroing them. The mode is switched LAST, so it
	# never comes up against a spacing the code has not set yet.
	if data.size() >= idx + 9:
		chunk_manager.set_lod_distance(clampi(data[idx], 0, 64)); idx += 1
		chunk_manager.set_far_lod_distance(clampi(data[idx], 0, 64)); idx += 1
		chunk_manager.set_lod_detail_level(_unpack_float16(data, idx, 0.125, 1.0, 1000.0)); idx += 2
		chunk_manager.set_far_lod_detail_level(_unpack_float16(data, idx, 0.125, 1.0, 1000.0)); idx += 2
		chunk_manager.set_lod_grid_spacing(clampi(data[idx], 8, 128)); idx += 1
		chunk_manager.set_lod_grid_outer_rings(clampi(data[idx], 0, 100)); idx += 1
		chunk_manager.set_lod_grid_enabled(data[idx] != 0)
	chunk_manager.set_smooth_lighting((flags & (1 << 0)) != 0)
	_schedule_save()
	return true

# Render: the atmosphere and quality switches. The LOD ladder and the far field used to
# travel here; their rows stand on Advanced Rendering now and travel in that area's FAR
# code, so this is version 2 without them. Version 1 codes - theirs - still import, both
# because this reader still knows that layout, and because the fields land where they
# always did (see _import_render_code).
func _export_render_code() -> String:
	var data := PackedByteArray()
	data.append(2)
	var flags := 0
	flags |= (1 if (godrays_node.visible if godrays_node else _default_godrays) else 0) << 0
	flags |= (1 if chunk_manager.get_mipmaps_enabled() else 0) << 1
	flags |= (1 if chunk_manager.get_textures_enabled() else 0) << 2
	flags |= (1 if chunk_manager.get_compression_enabled() else 0) << 3
	# Bits 4-7: God Ray Quality as 25% steps, stored as index+1 so zero (an old
	# code, or 100%'s absence) means the default.
	var quality: int = godrays_node.quality if godrays_node else _default_godrays_quality
	flags |= ((clampi(int(round(float(quality) / 25.0)) - 1, 0, 7) + 1) << 4)
	data.append(flags)
	data.append(clampi(chunk_manager.get_fog_mode(), 0, 3))
	data.append(clampi(int(get_viewport().msaa_3d), 0, 3))
	# Mipmap bias is the one signed value: shift it into range before packing.
	data.append_array(_pack_float16(chunk_manager.get_mipmap_bias() + 4.0, 0.0, 8.0, 100.0))
	return _format_cs_code("FR", _base32_encode(data))

func _import_render_code(code: String) -> bool:
	# Version 2 is this payload without the LOD bytes; version 1 is the one that had them
	# in the middle, read at exactly the offsets it always was.
	var data := _decode_section_code(code, "FR", 5, 2)
	if data.is_empty() or (data[0] == 1 and data.size() < 12):
		return false
	var flags := data[1]
	chunk_manager.set_fog_mode(clampi(data[2], 0, 3))
	if data[0] >= 2:
		chunk_manager.set_mipmap_bias(_unpack_float16(data, 4, 0.0, 8.0, 100.0) - 4.0)
	else:
		# A code written before the LOD rows moved: its numbers are here, so they are
		# applied here rather than dropped - the section that shows them is another one,
		# which is why its own import finishes by refreshing those rows.
		chunk_manager.set_lod_distance(clampi(data[4], 0, 64))
		chunk_manager.set_far_lod_distance(clampi(data[5], 0, 64))
		chunk_manager.set_lod_detail_level(_unpack_float16(data, 6, 0.125, 1.0, 1000.0))
		chunk_manager.set_far_lod_detail_level(_unpack_float16(data, 8, 0.125, 1.0, 1000.0))
		chunk_manager.set_mipmap_bias(_unpack_float16(data, 10, 0.0, 8.0, 100.0) - 4.0)
	if godrays_node:
		godrays_node.visible = (flags & (1 << 0)) != 0
		var quality_bits := (flags >> 4) & 0x0F
		godrays_node.quality = _default_godrays_quality if quality_bits == 0 else quality_bits * 25
	chunk_manager.set_mipmaps_enabled((flags & (1 << 1)) != 0)
	chunk_manager.set_textures_enabled((flags & (1 << 2)) != 0)
	chunk_manager.set_compression_enabled((flags & (1 << 3)) != 0)
	get_viewport().msaa_3d = clampi(data[3], 0, 3) as Viewport.MSAA
	_schedule_save()
	return true

# Screen shaders: the whole stack's switches and uniforms in one code, so a CRT
# dialled in on one machine can be handed to another. The layout is the
# registry's own order - a byte per switch, a byte per bool, two bytes per float
# against that param's range - and the import insists the code is exactly that
# long, so a code from a registry with different shaders is refused instead of
# landing half-applied.
# (`total` and not `size`, which is a property of every Control.)
func _shader_code_size() -> int:
	var total := 0
	for definition in _shader_definitions():
		total += 1
		for param in definition.get("params", []):
			total += 1 if String(param.get("type", "float")) == "bool" else 2
	return total

# The quantisation a param's two bytes can carry: its own step where that fits.
# (`units` and not `scale`, which is a property of every Control.)
func _shader_param_scale(param: Dictionary) -> float:
	var step := float(param.get("step", 0.01))
	var units := (1.0 / step) if step > 0.0 else 100.0
	var max_value := float(param.get("max", 1.0))
	if max_value > 0.0 and max_value * units > 65535.0:
		units = floor(65535.0 / max_value)
	return maxf(units, 1.0)

func _export_shaders_code() -> String:
	var data := PackedByteArray()
	data.append(1)
	for definition in _shader_definitions():
		var id := String(definition.get("id", ""))
		data.append(1 if shader_overlay.is_enabled(id) else 0)
		for param in definition.get("params", []):
			var key := String(param.get("key", ""))
			if String(param.get("type", "float")) == "bool":
				data.append(1 if bool(shader_overlay.get_value(id, key)) else 0)
			else:
				data.append_array(_pack_float16(float(shader_overlay.get_value(id, key)),
					float(param.get("min", 0.0)), float(param.get("max", 1.0)),
					_shader_param_scale(param)))
	return _format_cs_code("FS", _base32_encode(data))

func _import_shaders_code(code: String) -> bool:
	if not shader_overlay:
		return false
	var code_size := _shader_code_size()
	var data := _decode_section_code(code, "FS", code_size)
	if data.is_empty() or data.size() != code_size + 1:
		return false
	var idx := 1
	for definition in _shader_definitions():
		var id := String(definition.get("id", ""))
		shader_overlay.set_enabled(id, (data[idx] & 1) != 0)
		idx += 1
		for param in definition.get("params", []):
			var key := String(param.get("key", ""))
			if String(param.get("type", "float")) == "bool":
				shader_overlay.set_value(id, key, (data[idx] & 1) != 0)
				idx += 1
			else:
				shader_overlay.set_value(id, key, _unpack_float16(data, idx,
					float(param.get("min", 0.0)), float(param.get("max", 1.0)),
					_shader_param_scale(param)))
				idx += 2
	_schedule_save()
	return true

# Helper functions for compact encoding
func _pack_float16(value: float, min_val: float, max_val: float, scale_factor: float) -> PackedByteArray:
	var scaled := clampf(value, min_val, max_val) * scale_factor
	var uint16 := int(round(scaled))
	return PackedByteArray([uint16 & 0xFF, (uint16 >> 8) & 0xFF])

func _unpack_float16(data: PackedByteArray, idx: int, min_val: float, max_val: float, scale_factor: float) -> float:
	var uint16 := data[idx] | (data[idx + 1] << 8)
	return clampf(float(uint16) / scale_factor, min_val, max_val)

func _pack_color32(c: Color) -> PackedByteArray:
	return PackedByteArray([
		int(c.r * 255),
		int(c.g * 255),
		int(c.b * 255),
		int(c.a * 255)
	])

func _unpack_color32(data: PackedByteArray, idx: int) -> Color:
	return Color(
		data[idx] / 255.0,
		data[idx + 1] / 255.0,
		data[idx + 2] / 255.0,
		data[idx + 3] / 255.0
	)

func _format_cs_code(prefix: String, encoded: String) -> String:
	# Format like CS: PREFIX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX
	var result := prefix + "-"
	var chunk_size := 5
	for i in range(0, encoded.length(), chunk_size):
		if i > 0:
			result += "-"
		var end := mini(i + chunk_size, encoded.length())
		result += encoded.substr(i, end - i)
	return result

# Base32 encoding (A-Z, 2-7) - more compact than hex, no overflow issues
const BASE32_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"

func _base32_encode(data: PackedByteArray) -> String:
	if data.is_empty():
		return ""
	
	var result := ""
	var buffer := 0
	var bits_left := 0
	
	for byte in data:
		buffer = (buffer << 8) | byte
		bits_left += 8
		
		while bits_left >= 5:
			bits_left -= 5
			var index = (buffer >> bits_left) & 0x1F
			result += BASE32_CHARS[index]
	
	# Handle remaining bits
	if bits_left > 0:
		var index = (buffer << (5 - bits_left)) & 0x1F
		result += BASE32_CHARS[index]
	
	return result

func _base32_decode(encoded: String) -> PackedByteArray:
	if encoded.is_empty():
		return PackedByteArray()
	
	var data := PackedByteArray()
	var buffer := 0
	var bits_left := 0
	
	# Case-insensitive: convert to uppercase for lookup
	encoded = encoded.to_upper()
	
	for ch in encoded:
		var index := BASE32_CHARS.find(ch)
		if index == -1:
			return PackedByteArray()  # Invalid character
		
		buffer = (buffer << 5) | index
		bits_left += 5
		
		while bits_left >= 8:
			bits_left -= 8
			data.append((buffer >> bits_left) & 0xFF)
	
	return data

func _input(event):
	if is_open and _capturing_action != "":
		# A binding capture is waiting: swallow the next key/button press (or
		# escape to cancel) so it neither closes the menu nor leaks to gameplay.
		if _capture_binding(event):
			get_viewport().set_input_as_handled()
			return
	if not event.is_action_pressed("ui_cancel"):
		return
	if get_viewport().is_input_handled():
		return
	if is_open:
		var back := _back_page_for(_current_page)
		if back == "":
			_close()
		else:
			_show_page(back)
		get_viewport().set_input_as_handled()
	# `settings_open` is the flag every overlay that takes the mouse sets, so it is
	# how the pause menu knows another one (the lab, the title's panels) owns Escape.
	elif not player_controller.is_chat_open() and not player_controller.is_inventory_open() \
			and not player_controller.is_table_menu_open() \
			and not player_controller.is_settings_open():
		_open()
		get_viewport().set_input_as_handled()

## Escape's page map: the page that steps back to, or "" to close the menu.
## The editors are opened FROM Tools, so that is where they return - Escape out
## of a tool lands on the list of tools, not on the pause menu it took two
## presses to leave.
func _back_page_for(page: String) -> String:
	match page:
		"pause":
			return ""
		"skin_maker", "block_maker":
			return "tools"
		_:
			return "pause"

## Opened from outside the menu: a tool that took the screen over (the Liquid
## Texture Lab) closes this menu to open, so Escape out of it comes back here, to
## the Tools page it was launched from.
func open_tools_page() -> void:
	_open()
	_show_page("tools")

func _open():
	is_open = true
	mouse_filter = Control.MOUSE_FILTER_STOP
	_blur_begin()
	_invalidate_pages()
	_show_page("pause")
	show()
	# The pages were just rebuilt, so their titles start white: put the pulse's
	# colour on them now rather than a frame later.
	_title_pulse = 0.0
	_pulse_shader_titles()
	set_process(true)
	player_controller.set_settings_open(true)

func _close():
	is_open = false
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	_blur_end()
	set_process(false)
	hide()
	player_controller.set_settings_open(false)
	_save_settings()

# The world behind the menu, blurred by the same registry pass the inventory uses
# and at the inventory's own strength and offset. Values first, then the switch, so
# the first frame the menu is up is already its own blur rather than a frame of the
# world's; the chain drops under the HUD before the switch, so the menu, its scrim
# and its vignette are never painted by it.
func _blur_begin() -> void:
	var overlay := get_node_or_null("/root/Main/HUD/ShaderOverlay") as ShaderOverlay
	if overlay == null or _blur_active:
		return
	_blur_active = true
	_blur_before_enabled = overlay.is_enabled(PANEL_BLUR_ID)
	_blur_before_amount = float(overlay.get_value(PANEL_BLUR_ID, "blur_amount"))
	_blur_before_radius = float(overlay.get_value(PANEL_BLUR_ID, "blur_radius"))
	# The chain records the player's own numbers before the panel's replace them, so a
	# settings save taken while the menu is up writes those and not the panel's blur. It
	# drops the pass under the HUD before it is switched on.
	var chain := overlay.get_node_or_null(NodePath("BlurChain"))
	if chain != null:
		chain.call("begin_panel_blur", PANEL_BLUR_STRENGTH, PANEL_BLUR_OFFSET)
	overlay.set_value(PANEL_BLUR_ID, "blur_amount", PANEL_BLUR_STRENGTH)
	overlay.set_value(PANEL_BLUR_ID, "blur_radius", PANEL_BLUR_OFFSET)
	if chain != null:
		chain.call("set_under_hud", true)
	overlay.set_enabled(PANEL_BLUR_ID, true)


func _blur_end() -> void:
	if not _blur_active:
		return
	var overlay := get_node_or_null("/root/Main/HUD/ShaderOverlay") as ShaderOverlay
	_blur_active = false
	if overlay == null:
		return
	# The loan ends at the player's own state, which is the one taken before the panel ran
	# unless they replaced it: a Screen Blur switch they pressed on the Shaders page (or a
	# strength they dragged) is theirs, and closing the menu must not undo it.
	var chain := overlay.get_node_or_null(NodePath("BlurChain"))
	var state: Dictionary = chain.call("player_blur_state") if chain != null else {}
	if state.is_empty():
		overlay.set_value(PANEL_BLUR_ID, "blur_amount", _blur_before_amount)
		overlay.set_value(PANEL_BLUR_ID, "blur_radius", _blur_before_radius)
		overlay.set_enabled(PANEL_BLUR_ID, _blur_before_enabled)
	else:
		overlay.set_value(PANEL_BLUR_ID, "blur_amount", float(state["blur_amount"]))
		overlay.set_value(PANEL_BLUR_ID, "blur_radius", float(state["blur_radius"]))
		overlay.set_enabled(PANEL_BLUR_ID, bool(state["enabled"]))
	if chain != null:
		chain.call("end_panel_blur")
		chain.call("set_under_hud", false)


# A page of sliders for a shader that is switched off changes nothing you can
# see, so that page's title breathes - darker and back, slowly. Nothing else on
# the page differs: the point is only to say which page you are looking at.
func _process(delta: float) -> void:
	_title_pulse += delta
	_pulse_shader_titles()

func _pulse_shader_titles() -> void:
	if _shader_page_titles.is_empty():
		return
	var wave := 0.5 + 0.5 * sin(TAU * TITLE_PULSE_HZ * _title_pulse)
	var shade := lerpf(TITLE_PULSE_LOW, 1.0, wave)
	for page_name in _shader_page_titles:
		var title: Label = _shader_page_titles[page_name]
		if not is_instance_valid(title):
			continue
		var id := String(page_name).trim_prefix("shader_")
		var on: bool = shader_overlay != null and shader_overlay.is_enabled(id)
		title.add_theme_color_override("font_color",
			Color.WHITE if on else Color(shade, shade, shade))
