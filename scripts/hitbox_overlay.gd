extends Node
## Debug helper: press F3+H (toggle_hitboxes, bound to H, with the debug key held) to draw every
## body's collision box -- the player's and each mob's -- as world-space wireframe, in X-ray
## (depth test off) like the chunk grid beside it.
##
## Three decisions worth knowing before changing it:
##
##  * The box is the SIM's own, not the model's. The player's collision is a `PlayerSim` AABB:
##    `STANDING_SIZE` 0.6 x 1.8 x 0.6 and `SNEAKING_SIZE` 0.6 x 1.5 x 0.6
##    (`src/engine/player_controller.cpp`), mirrored here as constants for the body that has no
##    size of its own. A mob is not a player's height -- a goblin's box is 1.4375, from its
##    `data/mobs.json` "height" through `goblin.cpp::body_size()` -- so a body that reports its box
##    is drawn with that, and the constants are only the fallback. That box is what decides
##    whether a punch reaches, whether a goblin walks up a step and whether two bodies shove each
##    other; a box fitted to the drawn model would answer a different question, and one fitted to
##    the mesh at runtime would answer it in the wrong place.
##  * A body's node is the CENTRE of its footprint and its FEET: its box stands from `position.y`
##    up by `size.y`, and reaches half a body each way in x and z. Offsetting the centre by
##    `size * 0.5` on all three axes instead puts the box's near corner ON the node and runs the
##    body off to the south-east, which reads as "a box half a body off even though it is centred"
##    -- it is centred in y and half a body out in x and z.
##  * It is rebuilt EVERY frame, unlike the chunk grid, which only changes when the player's chunk
##    does: a body moves continuously, and a box left standing where the body was is worse than no
##    box at all.
##
## Only BODIES are drawn. A dropped pile has a box of its own in the physics (its own shape, its
## own turn) but none here: the question this overlay answers is where a body is, and a pile's
## art already answers where a pile is.
##
## Bodies further than `RADIUS` from the player and every body past `MAX_BODIES` are skipped: a
## crowd of five hundred goblins is a wall of lines that answers nothing, and it would cost a mesh
## rebuild of six thousand lines a frame.

const TOGGLE_ACTION := "toggle_hitboxes"

# The sim's sizes (src/engine/player_controller.cpp, PlayerSim::STANDING_SIZE / SNEAKING_SIZE).
# The engine owns these numbers; this is the GDScript side of them, and the only place to change
# if the engine's change.
const STANDING_SIZE := Vector3(0.6, 1.8, 0.6)
const SNEAKING_SIZE := Vector3(0.6, 1.5, 0.6)

## The groups a body can be found in. Anything that joins one of these is drawn with a mob's box;
## a new mob joins a group and is listed here, exactly like the Entities row's own list in
## `debug_screen.gd`.
const MOB_GROUPS := ["goblin"]

# How far from the player a body is still worth drawing, and how many in total.
const RADIUS := 48.0
const MAX_BODIES := 64

const COLOR_PLAYER := Color(0.4, 1.0, 0.45, 0.95)
const COLOR_MOB := Color(1.0, 0.3, 0.3, 0.85)

var _enabled := false
var _mesh_instance: MeshInstance3D = null
var _mesh := ImmediateMesh.new()
var _material: StandardMaterial3D = null
## What the last build drew: {"centre", "size", "kind"} per body. A probe reads this; nothing in
## the game does.
var _drawn: Array = []


func _ready() -> void:
	_material = StandardMaterial3D.new()
	_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	_material.vertex_color_use_as_albedo = true
	_material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	# See the header: a body inside a wall or under a liquid is one of the boxes worth seeing,
	# and a box clipped by terrain cannot show it.
	_material.no_depth_test = true
	_material.disable_receive_shadows = true


func _unhandled_input(event: InputEvent) -> void:
	if not event.is_action_pressed(TOGGLE_ACTION) or event.is_echo():
		return
	# The combo is F3+H: the action stays bound to H alone because the InputMap cannot hold a
	# modifier key (only shift/ctrl/alt/meta) in an event, so the debug key has to be held for H
	# on its own to do nothing. Same rule as the chunk grid's F3+B.
	if not Input.is_key_pressed(KEY_F3):
		return
	# Gameplay only, like the other debug keys: with the mouse released (chat, inventory, a menu)
	# the key belongs to whatever is open.
	if Input.mouse_mode != Input.MOUSE_MODE_CAPTURED:
		return
	set_enabled(not _enabled)


func _process(_delta: float) -> void:
	if not _enabled:
		return
	_build()


## Toggle from code as well as from the key (the probe drives this).
func set_enabled(on: bool) -> void:
	_enabled = on
	if not on:
		if _mesh_instance != null and is_instance_valid(_mesh_instance):
			_mesh_instance.visible = false
		return
	_ensure_instance()
	if _mesh_instance != null:
		_apply_material()
		_mesh_instance.visible = true
		_build()


func is_enabled() -> bool:
	return _enabled


func get_mesh_instance() -> MeshInstance3D:
	return _mesh_instance


## The boxes the last build drew, in world space.
func get_drawn_boxes() -> Array:
	return _drawn


# ---------------------------------------------------------------------------
# Geometry
# ---------------------------------------------------------------------------

func _build() -> void:
	_drawn.clear()
	_ensure_instance()
	if _mesh_instance == null:
		return

	var player := _player()
	var focus := player.global_position if player != null else Vector3.ZERO
	if player != null:
		var size := _size_of(player, STANDING_SIZE)
		_drawn.append({"centre": _body_centre(focus, size), "size": size, "kind": "player"})

	for group in MOB_GROUPS:
		for node in get_tree().get_nodes_in_group(group):
			if _drawn.size() >= MAX_BODIES:
				break
			var body := node as Node3D
			if body == null or not is_instance_valid(body):
				continue
			# The node is the centre of the footprint, and the box stands on its feet.
			var at := body.global_position
			if player != null and at.distance_to(focus) > RADIUS:
				continue
			var size := _size_of(body, STANDING_SIZE)
			_drawn.append({"centre": _body_centre(at, size), "size": size, "kind": "mob"})

	_mesh.clear_surfaces()
	_mesh.surface_begin(Mesh.PRIMITIVE_LINES, _material)
	for box in _drawn:
		_cube(box["centre"], box["size"], COLOR_PLAYER if box["kind"] == "player" else COLOR_MOB)
	_mesh.surface_end()
	_mesh_instance.visible = true


## Where a body's box is centred: half a body above the node's feet, and ON the node in x and z.
func _body_centre(at: Vector3, size: Vector3) -> Vector3:
	return at + Vector3(0.0, size.y * 0.5, 0.0)


## A body's box: what the body itself says its box is when it says anything (every mob does, from
## its data), otherwise the player's own -- sneaking or standing.
func _size_of(body: Node, standing: Vector3) -> Vector3:
	if body.has_method("body_size"):
		return body.call("body_size")
	if not body.has_method("is_sneaking"):
		return standing
	return SNEAKING_SIZE if bool(body.call("is_sneaking")) else standing


## One wireframe cube: the twelve edges, centred on `centre`.
func _cube(centre: Vector3, size: Vector3, color: Color) -> void:
	var half := size * 0.5
	var corners := []
	for i in 8:
		corners.append(centre + Vector3(
			half.x if (i & 1) != 0 else -half.x,
			half.y if (i & 2) != 0 else -half.y,
			half.z if (i & 4) != 0 else -half.z))
	for pair in [[0, 1], [2, 3], [4, 5], [6, 7], [0, 2], [1, 3], [4, 6], [5, 7],
			[0, 4], [1, 5], [2, 6], [3, 7]]:
		_line(corners[pair[0]], corners[pair[1]], color)


func _line(a: Vector3, b: Vector3, color: Color) -> void:
	# ImmediateMesh takes a colour per vertex; both ends carry the same one.
	_mesh.surface_set_color(color)
	_mesh.surface_add_vertex(a)
	_mesh.surface_set_color(color)
	_mesh.surface_add_vertex(b)


# ---------------------------------------------------------------------------
# Scene plumbing
# ---------------------------------------------------------------------------

func _ensure_instance() -> void:
	var scene_root := get_tree().current_scene if is_inside_tree() else null
	if scene_root == null:
		return
	if _mesh_instance != null and is_instance_valid(_mesh_instance) and \
			_mesh_instance.get_parent() == scene_root:
		return
	if _mesh_instance != null and is_instance_valid(_mesh_instance):
		_mesh_instance.queue_free()
	_mesh_instance = MeshInstance3D.new()
	_mesh_instance.name = "Hitboxes"
	_mesh_instance.mesh = _mesh
	_mesh_instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_mesh_instance.visible = false
	_apply_material()
	scene_root.add_child(_mesh_instance)


func _apply_material() -> void:
	if _mesh_instance != null and is_instance_valid(_mesh_instance):
		_mesh_instance.material_override = _material


func _player() -> Node3D:
	var scene_root := get_tree().current_scene if is_inside_tree() else null
	if scene_root == null:
		return null
	return scene_root.get_node_or_null("Player") as Node3D
