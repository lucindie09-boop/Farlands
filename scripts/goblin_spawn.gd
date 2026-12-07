extends Node
## Debug tool: the pause menu's Tools page has a "Spawn Goblin" and a "Spawn Zombie"
## button, and G spawns a goblin -- either way it puts the mob's own mesh on the block
## the player is looking at.
##
## A mob is an ENTITY, not scenery: the body is the native `Goblin` node -- moved by
## the PLAYER's own movement simulation (`ChunkManager.make_mob_body`), with the health
## its data/mobs.json entry states -- standing in the `pose_clone` group, which is the
## group PlayerController punches. Left-clicking one knocks it back with the base 0.4
## and the sprint bonus through the sim's own hurt window, and takes a half-heart, so
## it tumbles down a hill or off a ledge and dies on the twelfth hit instead of
## standing there. Nothing here builds the movement: the entity hands the world its
## wish direction and the world moves it.
##
## What makes one mob another is DATA, not a second build path: the body is told which
## entry in data/mobs.json it is (its attributes, its behaviour profile and its loot
## table all read that one name), and this tool hands it the mesh, model script, body
## offset and groups that entry's model needs. `MOBS` below is the whole of the
## difference between a goblin and a zombie.
##
## The model is a child of that body, and it is a BODY of its own: the mob's model script
## extends the player's own body -- the walk blend tree, the idle added over it, the lit
## per-cell material (the native PlayerModel) -- and splits its mesh into the six parts
## the clips turn. The objs are Blockbench's own exports in blocks already (the goblin
## 1.44 tall, the zombie 2.0, feet on y = 0), so nothing is scaled: only the body's own
## centre is shifted onto the body's origin, and it is turned to face the player who
## spawned it.
##
## The lighting is that body's, not this tool's, so a mob in a cave is dark, one under
## the open sky is lit and one beside a torch is warm -- the same light the player's
## body and the dropped items are drawn with, re-read every frame so a knocked-back mob
## is lit where it lands.
##
## ToolLoader makes this tool on first use (registered there as "goblin", the first mob
## it could spawn), so the meshes and their textures are not part of the launch.

## One entry per mob: the mesh it wears, the model script that splits it, and the shift that
## centres that mesh's body on the body's origin. The key is the mob's data/mobs.json name --
## the spawner writes it on the body as `mob_type`, and that is what picks its attributes, its
## behaviour profile and its loot table. It is also the body's own group (`_make_mob`): the
## old `goblin` group stays every body's, so the punch, /clearmobs and the HUD find all of them.
const MOBS := {
	"goblin": {
		"model": "res://assets/models/Goblin.obj",
		"model_class": "GoblinModel",
		# Its body (torso and legs) is centred on x -0.031, z -0.094: shift it onto the
		# origin instead of half a shoulder off the box the click is tested against.
		"offset": Vector3(0.031, 0.0, 0.094),
	},
	"zombie": {
		"model": "res://assets/models/zombie.obj",
		"model_class": "ZombieModel",
		# Its limbs are centred on x 0, z 0.094, and its head sits forward of them.
		"offset": Vector3(0.0, 0.0, -0.094),
	},
}
## The eye ray's reach, the same 10 blocks block placement uses.
const REACH := 10.0

var _meshes := {}
var _model_classes := {}


## The mesh and model script for one mob, read on first use. A mob name this tool does not
## know is a refusal rather than a goblin: the alternative is a body whose type and whose
## picture disagree.
func _load_mob(mob: String) -> bool:
	if _meshes.has(mob):
		return _meshes[mob] != null and ClassDB.class_exists(_model_classes[mob])
	var spec: Dictionary = MOBS.get(mob, {})
	if spec.is_empty():
		push_error("Mob spawner: \"%s\" is not one of %s" % [mob, ", ".join(MOBS.keys())])
		return false
	# The other half of the pair: a model with no data entry would still build -- the body
	# would fall back to the goblin's numbers and roll an empty table -- so it is refused here,
	# where the name is known, rather than spawn a mob that is not one. A host that loaded no
	# mobs at all (a probe's stub world) is not evidence against the name, so it falls through
	# to the body's own fallback constants; the game always has the registry loaded.
	if Mobs.attributes(mob).is_empty() and not Mobs.attributes("goblin").is_empty():
		push_error("Mob spawner: \"%s\" has no entry in data/mobs.json" % mob)
		return false
	# The obj names an .mtl that is not in the tree, so the imported mesh carries no
	# material: the drawn body's own material is the whole look (the model class).
	# The model is a native class now, so there is no script to parse here; the name is
	# kept so a bad entry is refused where the name is known.
	_meshes[mob] = load(str(spec["model"])) as Mesh
	_model_classes[mob] = str(spec["model_class"])
	return _meshes[mob] != null and ClassDB.class_exists(_model_classes[mob])


## One mob on the block being looked at. This is the whole entry point: the Tools page's
## buttons, the G key and `/summon` all ask ToolLoader for the tool by name and then call
## this with the mob they want.
func spawn(mob := "goblin") -> void:
	var scene_root := get_tree().current_scene
	if scene_root == null:
		return
	var chunk_manager := scene_root.get_node_or_null("ChunkManager")
	if chunk_manager == null or not chunk_manager.has_method("raycast_from_camera"):
		return
	# This is already the EYE ray along the look (it falls back to the camera only
	# where there is no player), so third person points where first person does.
	var hit: Dictionary = chunk_manager.raycast_from_camera(REACH)
	if not hit.get("success", false):
		print("%s: nothing within %d blocks to stand on" % [mob.capitalize(), int(REACH)])
		return
	if not _load_mob(mob):
		push_error("%s: the mesh or model script for \"%s\" did not load" % [mob.capitalize(), mob])
		return
	# place_position is the cell a block would go into, so the feet land on the
	# aimed face: on top when looking down at a block, beside it when looking at
	# a side.
	var cell: Vector3 = hit["place_position"]
	# The cell's CENTRE: `place_position` is a block's integer cell, and a body dropped on the
	# corner stands on the seam between four cells with its box half inside a wall (it would be
	# pinned there, unable to be knocked anywhere). This is the point a block would occupy.
	var at := Vector3(cell.x + 0.5, cell.y, cell.z + 0.5)
	_make_mob(scene_root, at, _yaw_facing_player(scene_root, at), mob)
	print("%s spawned at %s (in the cell the crosshair would place a block in)"
		% [mob.capitalize(), at])


## `count` mobs in a block-apart grid around the PLAYER, each stood on its own column's ground.
##
## This is what `/summon goblin 100` and `/summon zombie 20` call. The crosshair ray is the wrong
## tool for a crowd -- a hundred bodies on one block fall through each other and push each other
## off the ledge -- so the grid is centred on the player and every column is dropped onto the first
## solid block within a few blocks of his feet. A column with no ground in that band (a cliff, a
## cave roof, the inside of a hill) is skipped rather than filled with a body stuck in stone, and
## the count returned is what landed, so the command can say how many had nowhere to stand.
func spawn_many(count: int, mob := "goblin") -> int:
	var scene_root := get_tree().current_scene
	if scene_root == null or count <= 0:
		return 0
	var chunk_manager := scene_root.get_node_or_null("ChunkManager")
	var player := scene_root.get_node_or_null("Player") as Node3D
	if chunk_manager == null or player == null or not chunk_manager.has_method("get_block"):
		return 0
	if not _load_mob(mob):
		push_error("%s: the mesh or model script for \"%s\" did not load" % [mob.capitalize(), mob])
		return 0
	var origin := player.global_position
	var made := 0
	# Rings outward from the player, not a fixed square: a summon on a ledge, a pier or the rim of a
	# cliff has most of its near columns over nothing, and a square the size of the crowd would
	# give up there. Each ring is one block wider, and the walk stops the moment the crowd is made.
	for ring in range(0, SUMMON_RINGS + 1):
		if made >= count:
			break
		for cell in _ring(ring):
			if made >= count:
				break
			var x := origin.x + float(cell.x) * SPACING
			var z := origin.z + float(cell.y) * SPACING
			# Not on the player, and not on a body already standing there: a second /summon is a
			# crowd that spreads, not two goblins in one skin.
			if Vector2(x - origin.x, z - origin.z).length() < 1.5:
				continue
			if _occupied(scene_root, x, z):
				continue
			var ground := _ground_y(chunk_manager, x, z, origin.y)
			if ground == NO_GROUND:
				continue
			var at := Vector3(x, float(ground) + 1.0, z)
			_make_mob(scene_root, at, _yaw_facing_player(scene_root, at), mob)
			made += 1
	return made


## The cells of one square ring around the player, in blocks: ring 0 is nobody, ring 1 is the eight
## around him, and ring n is the `max(|dx|, |dz|) == n` square. `Vector2i` is the (x, z) offset.
func _ring(ring: int) -> Array[Vector2i]:
	var out: Array[Vector2i] = []
	if ring <= 0:
		return out
	for dx in range(-ring, ring + 1):
		out.append(Vector2i(dx, -ring))
		out.append(Vector2i(dx, ring))
	for dz in range(-ring + 1, ring):
		out.append(Vector2i(-ring, dz))
		out.append(Vector2i(ring, dz))
	return out


## Whether a mob already stands within a body's width of this column.
func _occupied(scene_root: Node, x: float, z: float) -> bool:
	for node in get_tree().get_nodes_in_group("goblin"):
		if not scene_root.is_ancestor_of(node) or not (node is Node3D):
			continue
		var at: Vector3 = (node as Node3D).global_position
		if Vector2(at.x - x, at.z - z).length() < 0.75:
			return true
	return false


## The y of the highest block a body can stand on at this column, searched from `feet_y` down:
## the first cell that is not air, with two cells of air above it. `NO_GROUND` where the whole
## band is air or the column is solid to the top of the band.
func _ground_y(chunk_manager: Node, x: float, z: float, feet_y: float) -> int:
	var cx := floori(x)
	var cz := floori(z)
	var top := floori(feet_y) + GROUND_UP
	var bottom := floori(feet_y) - GROUND_DOWN
	for y in range(top, bottom - 1, -1):
		if int(chunk_manager.get_block(cx, y, cz)) == 0:
			continue
		if int(chunk_manager.get_block(cx, y + 1, cz)) != 0:
			return NO_GROUND  # solid above it: a roof, not a floor
		if int(chunk_manager.get_block(cx, y + 2, cz)) != 0:
			return NO_GROUND
		return y
	return NO_GROUND


## One mob body at `at`, facing along `yaw`, with its own model on it. The one place a mob is
## built: `spawn()` places one on the aimed block, `spawn_many()` places the crowd.
func _make_mob(scene_root: Node, at: Vector3, yaw: float, mob: String) -> Node3D:
	var spec: Dictionary = MOBS[mob]
	var body := Goblin.new()
	body.name = mob.capitalize()
	# The mob it IS, before it enters the tree: that is when the body reads its attributes,
	# its behaviour profile and its loot table, all by this one name.
	body.set("mob_type", mob)
	# The K dummy's group: PlayerController punches the body in it that is nearest
	# along the aim ray, and calls `apply_knockback` on it. `goblin` is the MOBS group
	# every body joins (the name predates the second mob: the punch, the debug HUD,
	# /clearmobs and the spikes logger all read it), and the mob's own group lets a
	# probe find one kind without walking the other.
	body.add_to_group("pose_clone")
	body.add_to_group("goblin")
	body.add_to_group(mob)
	# Positioned BEFORE add_child: dummy.gd's _ready snapshots this as its tick
	# position, and its interpolation then renders around it every frame.
	body.position = at
	scene_root.add_child(body)

	# The model rides the body: the child's own offset centres the mesh on the box
	# the punch is tested against, and the yaw only ever turns the picture, never the
	# body, so the physics stays axis-aligned. The model is a native class of its own
	# now (GoblinModel, or ZombieModel under it), which is what a model script used to
	# be: it extends the player's body, so it carries the same clips and rig pivots.
	var model := ClassDB.instantiate(_model_classes[mob]) as PlayerModel
	model.name = "Model"
	# Handed over before the body enters the tree: the model builds its rig from this
	# mesh at `_ready`, and captures each part's rest rotation there.
	model.set("source_mesh", _meshes[mob])
	model.position = spec["offset"]
	model.rotation.y = yaw
	body.add_child(model)
	return body



## How far apart `spawn_many` stands its grid, in blocks: a body's own box is about 0.6 wide, so
## one block is a crowd that is touching without overlapping.
const SPACING := 1.0
## How many rings out `spawn_many` will look for ground: 24 blocks is a crowd the player is standing
## in the middle of, and a summon that needs more room than that is a summon on a featureless ledge.
const SUMMON_RINGS := 24
## The band `spawn_many` looks for ground in, around the player's own feet: enough for a slope or
## a step down, not enough to place a body on a cave floor under the hill.
const GROUND_UP := 4
const GROUND_DOWN := 8
## `_ground_y`'s "nothing to stand on": a y no column can have.
const NO_GROUND := -2147483648

## Every mob's face looks down its own -Z, so this is the yaw that maps -Z onto
## the direction from the spawn cell to the player.
func _yaw_facing_player(scene_root: Node, at: Vector3) -> float:
	var player := scene_root.get_node_or_null("Player") as Node3D
	if player == null:
		return 0.0
	var dir: Vector3 = player.global_position - at
	return atan2(-dir.x, -dir.z)
