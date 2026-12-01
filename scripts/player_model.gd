extends Node3D

## The third-person body's frame is the native `PlayerModel` class
## (src/godot_bindings/player_model*.cpp). The node itself has to stay a plain
## `Node3D`: Main.tscn attaches this script to an instance of player.glb, and a
## native class cannot be attached to an existing Node3D. So this wrapper owns one
## `PlayerModel` helper and forwards the surface the scene, the probes, the goblin
## and the settings menu use. `goblin_model.gd` still extends this file and
## overrides the hooks the native helper dispatches through the script
## (`_make_body_material`, `_held_arm_name`, `_inspect_arm`, `_inspect_sign`,
## `_track_head_look`, `_arms_are_batched`, `_push_batch_hands`, `_skin_albedo`).

signal texel_painted(px: int, py: int, old_color: Color, new_color: Color)

var _native: PlayerModel = null

# The timing constants the goblin half reads from this base. The native helper has
# its own copies; these keep `goblin_model.gd` compiling as the subclass it is.
const LIGHT_EASE_TIME := 0.15
const LIGHT_REFRESH_SECONDS := 0.25
const LIGHT_SNAP := 1.0 / 512.0
const HAND_FEED_SECONDS := 0.1
const SWING_EASE := 0.4
const TICK_RATE := 20.0
const MC_FULL_SWING_SPEED := 5.0
const MC_CYCLE_SECONDS := 0.4716
const HELD_ARM := "arm"
const HELD_ARM_PIVOT := "HeldArmPivot"
const HELD_ARM_PITCH := 18.0
const HELD_ARM_SWING := 0.5
const HELD_MIRROR_YAW := 180.0
const TREE_PRIORITY := -1


func _init() -> void:
	_create_native()


func _create_native() -> void:
	_native = PlayerModel.new()
	_native.bind_owner(self)
	# The signal is the native helper's; this node is what scenes connect to, so it is
	# relayed rather than left on a helper that is deliberately not in the tree.
	_native.texel_painted.connect(_on_native_texel_painted)


func _on_native_texel_painted(px: int, py: int, old_color: Color, new_color: Color) -> void:
	texel_painted.emit(px, py, old_color, new_color)


func _ready() -> void:
	if _native == null:
		_create_native()
	_native.native_ready()


func _process(delta: float) -> void:
	if _native != null:
		_native.native_process(delta)


func _exit_tree() -> void:
	# Reparenting (the controller moves this node under ModelPivot) also leaves the
	# tree. Keep the helper alive there; only a real deletion frees it.
	if _native != null:
		_native.native_exit_tree()


func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE and _native != null:
		_native.free()
		_native = null


# --- the fields a body's own goblin half and the probes read directly ----------------

@export var skin_texture: Texture2D:
	get:
		return _native.get("skin_texture") if _native != null else null
	set(value):
		if _native != null:
			_native.set("skin_texture", value)

var skip_head_look: bool:
	get:
		return bool(_native.get("skip_head_look")) if _native != null else false
	set(value):
		if _native != null:
			_native.set("skip_head_look", value)

var inspect_pose: bool:
	get:
		return bool(_native.get("inspect_pose")) if _native != null else false
	set(value):
		if _native != null:
			_native.set("inspect_pose", value)

var inspect_pitch: float:
	get:
		return float(_native.get("inspect_pitch")) if _native != null else 0.0
	set(value):
		if _native != null:
			_native.set("inspect_pitch", value)

var _body_material: ShaderMaterial:
	get:
		return _native.get("_body_material") if _native != null else null

var _body_meshes: Array:
	get:
		return _native.get("_body_meshes") if _native != null else []

var _chunk_manager: Node:
	get:
		return _native.get("_chunk_manager") if _native != null else null

var _body_height: float:
	get:
		return float(_native.get("_body_height")) if _native != null else 0.0

var _body_light: Vector4:
	get:
		return _native.get("_body_light") if _native != null else Vector4.ZERO
	set(value):
		if _native != null:
			_native.set("_body_light", value)

var _body_light_ready: bool:
	get:
		return bool(_native.get("_body_light_ready")) if _native != null else false

var _clip_player: AnimationPlayer:
	get:
		return _native.get("_clip_player") if _native != null else null
	set(value):
		if _native != null:
			_native.set("_clip_player", value)

var _tree: AnimationTree:
	get:
		return _native.get("_tree") if _native != null else null
	set(value):
		if _native != null:
			_native.set("_tree", value)

var _clip: String:
	get:
		return String(_native.get("_clip")) if _native != null else ""

var _clip_rest: Dictionary:
	get:
		return _native.get("_clip_rest") if _native != null else {}

var _swing: float:
	get:
		return float(_native.get("_swing")) if _native != null else 0.0
	set(value):
		if _native != null:
			_native.set("_swing", value)

var _run_time: float:
	get:
		return float(_native.get("_run_time")) if _native != null else 0.0
	set(value):
		if _native != null:
			_native.set("_run_time", value)

var _idle_time: float:
	get:
		return float(_native.get("_idle_time")) if _native != null else 0.0
	set(value):
		if _native != null:
			_native.set("_idle_time", value)

var _native_posed: bool:
	get:
		return bool(_native.get("_native_posed")) if _native != null else false
	set(value):
		if _native != null:
			_native.set("_native_posed", value)

var _native_frame: bool:
	get:
		return bool(_native.get("_native_frame")) if _native != null else false
	set(value):
		if _native != null:
			_native.set("_native_frame", value)

var _scripted_frame: bool:
	get:
		return bool(_native.get("_scripted_frame")) if _native != null else false
	set(value):
		if _native != null:
			_native.set("_scripted_frame", value)

var _pose_native: bool:
	get:
		return bool(_native.get("_pose_native")) if _native != null else false

var _pose_rig: String:
	get:
		return String(_native.get("_pose_rig")) if _native != null else ""

var _held_swing_half: bool:
	get:
		return bool(_native.get("_held_swing_half")) if _native != null else false

var _head: Node3D:
	get:
		return _native.get("_head") if _native != null else null

var _chest_pivot: Node3D:
	get:
		return _native.get("_chest_pivot") if _native != null else null

var _held_arm: MeshInstance3D:
	get:
		return _native.get("_held_arm") if _native != null else null

var _held_pivot: Node3D:
	get:
		return _native.get("_held_pivot") if _native != null else null

var _swing_pivot: Node3D:
	get:
		return _native.get("_swing_pivot") if _native != null else null

var _other_pivot: Node3D:
	get:
		return _native.get("_other_pivot") if _native != null else null

var _held_item: MeshInstance3D:
	get:
		return _native.get("_held_item") if _native != null else null

var _offhand: Dictionary:
	get:
		return _native.get("_offhand") if _native != null else {}

var _main_hand_item: Dictionary:
	get:
		return _native.get("_main_hand_item") if _native != null else {}

var _held_meshes: Dictionary:
	get:
		return _native.get("_held_meshes") if _native != null else {}

var _speed_owner: Node:
	get:
		return _native.get("_speed_owner") if _native != null else null
	set(value):
		if _native != null:
			_native.set("_speed_owner", value)

var _speed_owner_resolved: bool:
	get:
		return bool(_native.get("_speed_owner_resolved")) if _native != null else false
	set(value):
		if _native != null:
			_native.set("_speed_owner_resolved", value)

var _hand_swing: float:
	get:
		return float(_native.get("_hand_swing")) if _native != null else 0.0
	set(value):
		if _native != null:
			_native.set("_hand_swing", value)

var _restart_blend: float:
	get:
		return float(_native.get("_restart_blend")) if _native != null else 1.0
	set(value):
		if _native != null:
			_native.set("_restart_blend", value)

var _hand_swing_strength: float:
	get:
		return float(_native.get("_hand_swing_strength")) if _native != null else 1.0
	set(value):
		if _native != null:
			_native.set("_hand_swing_strength", value)

var _inspect_share: float:
	get:
		return float(_native.get("_inspect_share")) if _native != null else 0.0

var uv_overlay_enabled: bool:
	get:
		return bool(_native.get("uv_overlay_enabled")) if _native != null else false
	set(value):
		if _native != null:
			_native.set("uv_overlay_enabled", value)

var paint_color: Color:
	get:
		return _native.get("paint_color") if _native != null else Color.WHITE
	set(value):
		if _native != null:
			_native.set("paint_color", value)


# --- methods -------------------------------------------------------------------------

func rig_parts() -> Array:
	return _native.call("rig_parts") if _native != null else []


func _apply_rest_pose() -> void:
	if _native != null:
		_native.call("_apply_rest_pose")


func _bake_pose_tables(parts: Array) -> void:
	if _native != null:
		_native.call("_bake_pose_tables", parts)


func _make_body_material() -> ShaderMaterial:
	return _native.call("_make_body_material") if _native != null else null


func _inspect_sign() -> float:
	return float(_native.call("_inspect_sign_native")) if _native != null else -1.0


func _feed_material(material: ShaderMaterial) -> void:
	if _native != null:
		_native.call("feed_material", material)


func _on_swung(strength: float) -> void:
	if _native != null:
		_native.call("_on_swung", strength)


func _track_head_look() -> void:
	if _native != null:
		_native.call("_track_head_look_native")


func _feed_hands() -> void:
	if _native != null:
		_native.call("_feed_hands")


func _apply_hand_swing(delta: float) -> void:
	if _native != null:
		_native.call("_apply_hand_swing", delta)


func _walk_speed() -> float:
	return float(_native.call("_walk_speed")) if _native != null else 0.0


func _full_swing_rate() -> float:
	return float(_native.call("_full_swing_rate")) if _native != null else 1.0


func _resolve_speed_owner() -> Node:
	return _native.call("_resolve_speed_owner") if _native != null else null


func set_inspect_pose(on: bool, pitch := 0.0) -> void:
	if _native != null:
		_native.call("set_inspect_pose", on, pitch)


func hold_offhand(arm_name: String, id: int, facing := 1.0) -> void:
	if _native != null:
		_native.call("hold_offhand", arm_name, id, facing)


func hold_main(arm_name: String, id: int, facing := 1.0) -> void:
	if _native != null:
		_native.call("hold_main", arm_name, id, facing)


func get_offhand_global_position() -> Vector3:
	return _native.call("get_offhand_global_position") if _native != null else global_position


func get_main_hand_global_position() -> Vector3:
	return _native.call("get_main_hand_global_position") if _native != null else global_position


func set_uv_overlay(enabled: bool) -> void:
	if _native != null:
		_native.call("set_uv_overlay", enabled)


func apply_skin_texture() -> void:
	if _native != null:
		_native.call("apply_skin_texture")


func set_paint_color(color: Color) -> void:
	if _native != null:
		_native.call("set_paint_color", color)


func paint_texel(uv: Vector2, color: Color) -> void:
	if _native != null:
		_native.call("paint_texel", uv, color)


func undo_texel(px: int, py: int, color: Color) -> void:
	if _native != null:
		_native.call("undo_texel", px, py, color)


func get_paint_image() -> Image:
	return _native.call("get_paint_image") if _native != null else null


func load_skin_image(img: Image) -> void:
	if _native != null:
		_native.call("load_skin_image", img)


func apply_gray_noise(base: Image, noise_map: Image, amount: float) -> void:
	if _native != null:
		_native.call("apply_gray_noise", base, noise_map, amount)


func set_noise(severity: float) -> void:
	if _native != null:
		_native.call("set_noise", severity)


func fill_uv_rect(lo: Vector2, hi: Vector2, color: Color) -> void:
	if _native != null:
		_native.call("fill_uv_rect", lo, hi, color)


func fill_box_local(lo: Vector2, hi: Vector2, color: Color) -> void:
	if _native != null:
		_native.call("fill_box_local", lo, hi, color)


func _manager() -> Node:
	return _native.call("_manager") if _native != null else null
