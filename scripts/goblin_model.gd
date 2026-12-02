extends PlayerModel

## The goblin's body, drawn as the player's body is.
##
## It IS the player's body: the same two clips, the same blend tree
## (the native `PlayerModel` -- the rest pose blended into the run by the walk amount,
## the idle added over it), the same walk-amount-from-speed rule, the same world light
## on a cell's own light. What differs is only what a body wears and how it hangs
## together, and both are here:
##
##   - the picture: Goblin.png, not the skin (the skin is a 64x64 atlas with a
##     painter attached, and a goblin has neither).
##   - the rig: `Goblin.obj` is ONE mesh of ELEVEN surfaces, authored in Blockbench
##     as eleven named boxes (`leg`, `leg`, `torso`, `arm`, `arm`, `head`, `ear`,
##     `ear`, `chin`, `nose`, `nose` -- the ears, chin and nose are the head's). A
##     surface cannot be turned on its own, so the boxes are split back into the
##     parts, and each part is hung from its own joint (_build_rig).
##   - the head: it is the goblin's own. `goblin.cpp` turns the whole model to look
##     about, so there is nothing for a head to track (see _track_head_look).
##
## Everything else -- the walk's fade, the idle that is never re-entered, the lit
## material per part -- comes from the parent unchanged.

## The goblin's skin: one texture for all eleven surfaces (the obj's .mtl is not in
## the tree, so this is the whole look).
const GOBLIN_TEXTURE: Texture2D = preload("res://assets/models/Goblin.png")

## Surface index -> rig part, in the obj's own order (which is the import's order, one
## surface per `o` block). The parts are named what the clips and the parent class
## expect (`arm`/`leg` on the -x side, `arm2`/`leg2` on +x), so a clip's tracks find
## them without a remap: the goblin walks with the player's own clip paths.
const PART_SURFACES := {
	"leg": [0],
	"leg2": [1],
	"torso": [2],
	"arm": [3],
	"arm2": [4],
	"head": [5, 6, 7, 8, 9, 10],
}

## The surfaces whose box a part's JOINT is read from, when that is not simply all of them.
## The head is the case: its ears, chin and nose are pieces ATTACHED to it, so they ride
## with the turn -- but a joint averaged over them lands in front of the neck (the nose
## pushes it forward) and below it (the chin drags it down), and a head turning about a
## point in front of its neck sweeps sideways instead of turning where it sits. The joint
## is the head box's own, which is the neck: the bottom of it, on the body's centre line.
const PART_JOINT_SURFACES := {"head": [5]}

## The batch every mob is DRAWN through (scripts/body_batch.gd): one MultiMesh per part,
## shared by the whole crowd. Forward+ instances MeshInstance3Ds that share a mesh and a
## material, but only up to a batch's own limit -- past it a hundred bodies cost ~30 draws
## instead of six (probes/probe_goblin_drawcalls.gd measures both) -- so the body goes through
## one MultiMesh per part, and each body writes its own six transforms into its own slot.
##
## A batch is one set of meshes and ONE material, so a second mob cannot ride the first mob's:
## each source mesh gets its own branch (its own node and its own skin), made on first use.
## A goblin crowd and a zombie crowd are two branches, each still one draw per part.
const BodyBatch := preload("res://scripts/body_batch.gd")
const BATCH_SHADER: Shader = preload("res://assets/shaders/body_batch.gdshader")
## One branch per SOURCE MESH, keyed by its instance id: {source, node, material}. The source is
## held in the entry, not just its id: an instance id can be reused once the mesh it named is
## freed, and the table must not answer a new mesh with an old crowd.
static var _branch_cache := {}
## This body's branch node and the material it draws with, resolved once in `_init_batch`.
var _batch: Node3D = null
var _batch_material: ShaderMaterial = null

## This body's slot in the batch ("-1" when it is drawn as its own MeshInstance3Ds: a preview,
## or a build with no world to light against).
var _batch_slot := -1

## This body's part nodes, in the batch's own part order (`body_batch.part_order`), built once at
## register: the frame's write is `write_parts` over this array and nothing else. A body used to
## walk `_body_meshes` every frame and hand the batch each part's NAME, which the batch then
## looked up in a dictionary -- six Strings, six name dispatches and six lookups a body a frame,
## for an order that cannot change after the rig is built.
var _batch_nodes: Array[Node3D] = []

## The mesh to split: Goblin.obj, handed over by the spawn tool before the body is
## added to the tree (the rig is built from it at `_ready`).
var source_mesh: Mesh = null

## The arm the offhand torch hangs from: `arm` is the -x side, and the mesh looks down
## its own -Z, so with up +Y its right is cross(-Z, +Y) = +X. That makes `arm2` (+x) the
## goblin's right hand and `arm` (-x) its LEFT -- the hand an offhand belongs in. (The
## player's rig faces +Z, which mirrors it: its `arm` is the right hand, see
## the native `PlayerModel`'s HELD_ARM.)
const OFFHAND_ARM := "arm"
## The goblin faces -Z where the player's rig faces +Z, so the seat and the sprite's turn
## are mirrored -- the native `PlayerModel`'s HELD_MIRROR_YAW, and probes/probe_goblin.gd holds
## the drawn torch to the mesh's face side.
const OFFHAND_FACING := -1.0

## The arm the MAIN hand's item hangs from: `arm2` is the +x side, which is the goblin's
## RIGHT -- the mirror of OFFHAND_ARM above, for the same reason (up +Y, looking down -Z, so
## the right hand is cross(-Z, +Y) = +X). A goblin holds what it picks up here: one item, and
## nothing in an inventory.
const MAIN_ARM := "arm2"
## The same mirrored seat the offhand takes, because it is the same mesh: the hand is the arm
## box's other end and the artwork is turned with it.
const MAIN_FACING := -1.0

## Which way a raised arm turns for the inspection pose (native `PlayerModel`'s `inspect_pose`):
## the pose is `rest * Quaternion(RIGHT, pitch * sign)`, and the sign is the MESH's rather
## than a copied number -- the player's rig faces +Z and comes forward on -18 degrees, while
## this one faces -Z, so the same "forward" is the opposite turn. Measured, not assumed:
## probes/probe_goblin.gd holds the raised hand in front of the mesh (negative z), above its
## rest, and inside the neck's own pitch limit.
const INSPECT_SIGN := 1.0

## What is drawn in the offhand right now (`src/godot_bindings/goblin.cpp`'s roll, as last read), so a
## frame that has not changed it costs one comparison and no work.
var _offhand_drawn := 0
## The same, for the main hand: what the body says it is holding there (`main_hand_item`).
var _main_drawn := 0

## How far a neck turns: 75 degrees either side of where the body faces, and 40 up or
## down. Past that the goblin would be looking out of the back of its head, and the game
## clamps a mob's look the same way rather than letting a goal spin a head round.
const HEAD_YAW_LIMIT := 1.309
const HEAD_PITCH_LIMIT := 0.698
## How fast a neck turns: 10 degrees a TICK, the game's own limit for a mob's head, which is
## a constant 200 degrees a second -- a whole 75-degree turn takes 7.5 ticks, about a third
## of a second. It is a RATE and not an ease: the head travels at the same speed the whole
## way. An ease races off the mark and creeps into the finish, which is what reads as a
## camera settling rather than a neck turning.
const HEAD_TURN_PER_TICK := 0.1745
## Seconds in a tick, and how long the DRAWN head takes to close on the tick's own step.
## The neck is the shape the rest of the body already has: a value that moves on the 20 Hz
## ticks and a drawn pose interpolated between them. Turning the drawn head at a flat rate
## instead gave a head that crawled frame by frame beside a body that glided.
const HEAD_STEP_SECONDS := 0.05
const HEAD_DRAW_EASE := 0.02
## How long the drawn head takes to get back to straight ahead when nothing is picked. Slower than a
## tracked look on purpose: a glance ending is the head turning back, and at the tracking ease a 40
## degree return landed in two frames, which reads as a snap rather than as a head moving.
const HEAD_REST_EASE := 0.12

## Where the head is looking (a world point), and this frame's length, kept here so the
## parent's `_process(delta)` can drive an ease that is stated in seconds.
var _look_point := Vector3.ZERO
var _head_delta := 1.0 / 60.0
## Until the goblin picks something to look at, the head keeps the rig's own rest pose:
## the point starts at the origin, and a head that turned toward THAT would be facing a
## spot in the world it has no business knowing about.
var _has_look := false
## The neck as the ticks see it (at most HEAD_TURN_PER_TICK a tick) and how far the last
## frame under a tick's worth of clock has got, which is what the drawn head eases onto.
var _step_q := Quaternion.IDENTITY
var _head_accum := 0.0


## A world point the head should look at (a random point around the goblin while it
## stands, the way it is walking while it walks). `goblin.cpp` is the only caller.
func look_at_point(point: Vector3) -> void:
	_look_point = point
	_has_look = true


## Back to straight ahead. The head eases there, nothing snaps: a glance that has run out
## is a head turning back, not a head being reset.
func clear_look() -> void:
	_has_look = false


func _process(delta: float) -> void:
	_head_delta = delta
	_sync_offhand()
	_sync_main_hand()
	native_process(delta)
	_push_batch()


## Draw whatever the body says is in its offhand, this frame.
##
## The body owns the roll (`src/godot_bindings/goblin.cpp`'s `offhand_item`), and it is read here
## rather than handed over once at load: a child's `_ready` runs BEFORE its parent's, so a
## value the body sets in `_ready` would be too late for a one-shot read. Reading it
## lazily is also what lets a probe force a roll by writing the field. A body with no such
## field -- a stub, or this model under a host that is not a goblin -- holds nothing.
func _sync_offhand() -> void:
	var id := _hand_id(HAND_FIELD_OFF, GETTER_OFF, _reader_off)
	if id == _offhand_drawn:
		return
	_offhand_drawn = id
	hold_offhand(OFFHAND_ARM, id, OFFHAND_FACING)


## Draw whatever the body says is in its MAIN hand, this frame -- the offhand's rule, for the
## offhand's reason: the field is read lazily (a child's `_ready` runs before its parent's), a
## body with no such field holds nothing, and a probe can force a hand by writing the field.
## Two things fill it: an item taken off the ground mid-loot, and a tool the goblin decided to
## keep. Clearing it is the same one comparison, and the hand empties.
func _sync_main_hand() -> void:
	var id := _hand_id(HAND_FIELD_MAIN, GETTER_MAIN, _reader_main)
	if id == _main_drawn:
		return
	_main_drawn = id
	hold_main(MAIN_ARM, id, MAIN_FACING)


## What a hand is read off the body, resolved ONCE per host.
##
## `has_method` + `call` per hand per frame is four name lookups and four dispatches a frame for
## two ints that are FIELDS of the body (`offhand_item` /
## `main_hand_item`) -- six hundred of them a frame at a hundred bodies, every frame, whether the
## hand changed or not. The field is read directly; a host that publishes only the getter (a
## probe's stub) is still answered, which is what the getters are for.
const HAND_FIELD_OFF := "offhand_item"
const HAND_FIELD_MAIN := "main_hand_item"
const GETTER_OFF := "get_offhand_item"
const GETTER_MAIN := "get_main_hand_item"
## The body the readers below were resolved against, so a re-parented model resolves again.
var _hand_body: Node = null
## How that body answers, per hand: `_READ_FIELD`, `_READ_GETTER` or `_READ_NONE`.
const _READ_NONE := 0
const _READ_FIELD := 1
const _READ_GETTER := 2
var _reader_off := _READ_NONE
var _reader_main := _READ_NONE


## The id in one hand, by whichever route this body's host was measured to answer on.
func _hand_id(field: String, getter: String, reader: int) -> int:
	var body := get_parent()
	if body == null:
		return 0
	if body != _hand_body:
		_hand_body = body
		_reader_off = _reader_for(body, HAND_FIELD_OFF, GETTER_OFF)
		_reader_main = _reader_for(body, HAND_FIELD_MAIN, GETTER_MAIN)
		reader = _reader_off if field == HAND_FIELD_OFF else _reader_main
	if reader == _READ_FIELD:
		var value: Variant = body.get(field)
		return 0 if value == null else int(value)
	if reader == _READ_GETTER:
		return int(body.call(getter))
	return 0


func _reader_for(body: Node, field: String, getter: String) -> int:
	# A field that answers anything but null exists (`var offhand_item := 0` answers 0, which is
	# not null), so this costs one read per host for the whole session.
	if body.get(field) != null:
		return _READ_FIELD
	if body.has_method(getter):
		return _READ_GETTER
	return _READ_NONE


## The arm an inspection raises is the main hand's (the native `PlayerModel`'s `inspect_pose`), and it
## turns the other way because this mesh looks down -Z.
func _inspect_arm() -> String:
	return MAIN_ARM


## The arm this body holds things in, so the shoulder pivot and the held-item pose are on the
## MAIN hand (the native `PlayerModel`'s `_held_arm_name`): a kept tool hangs at arm2 tilted forward by
## the same 18 degrees and swinging half as far as the walk, exactly as an item in the player's
## hand does, and the LEFT arm keeps its plain swing for the torch.
func _held_arm_name() -> String:
	return MAIN_ARM


func _inspect_sign() -> float:
	return INSPECT_SIGN


func _ready() -> void:
	# The parts have to exist before the native body does anything: it captures their rest
	# rotations to build the clips from, and lights every MeshInstance3D it can find.
	_build_rig()
	native_ready()
	# ...and only after it: the batch draws the body with that material, so the material has to
	# exist before the body joins it.
	_init_batch()


## The mob's own picture, in place of the skin. A second mob overrides this (and the two tables
## below) and reuses the whole rig, batch and clip set: the picture and the boxes are the only
## things its model states.
func _skin_albedo() -> Texture2D:
	return GOBLIN_TEXTURE


## Surface index -> rig part, for THIS mob's mesh. The default is the goblin's own split; a
## second mob's export with fewer surfaces states its own.
func _part_surfaces() -> Dictionary:
	return PART_SURFACES


## The surfaces a part's joint is read from, when that is not all of them (`PART_JOINT_SURFACES`).
func _joint_surfaces() -> Dictionary:
	return PART_JOINT_SURFACES


## Nothing aims a goblin's head but the goblin.
##
## The parent's head look is the PLAYER's: with no controller in the ancestor chain it
## falls back to the scene's Player node, which would turn every goblin's face toward
## wherever the player is looking. A goblin's head instead turns to the point its own
## look-around picked (`goblin_config.hpp`'s LOOK_CHANCE, and the way it is walking when it is),
## while its body only ever faces where it walks -- which is the difference between a mob
## looking at something and a mob spinning on the spot.
func _track_head_look() -> void:
	if _head == null:
		return
	# With nothing picked, straight ahead IS the rest: the rig's own pose, which is what a
	# mob reads as most of the time. A glance that has run out eases back here rather than
	# staying turned until something else asks.
	var want := Quaternion.IDENTITY
	if _has_look:
		# A head standing out of the tree (`_free_part_nodes`) has no global transform to ask: its
		# transform is MODEL-space, so its world position is the model's applied to it and the frame
		# its yaw is measured in is the model's own -- the same numbers the native neck uses
		# (body_pose_frame.cpp). Without this a goblin in a scripted frame (an inspection, a swing)
		# logged `!is_inside_tree()` every frame and aimed at the wrong place.
		var loose := not _head.is_inside_tree()
		var model_where := (self as Node3D).global_transform
		var head_world: Vector3 = model_where * _head.position if loose else _head.global_position
		var to := _look_point - head_world
		# In the head's parent's frame, so the model's yaw and the body's stillness are both
		# already accounted for: this quaternion is the head's own turn relative to the rig.
		var parent := _head.get_parent() as Node3D
		if (loose or parent != null) and to.length_squared() >= 0.01:
			var frame: Basis = model_where.basis if loose else parent.global_transform.basis
			var local: Vector3 = frame.inverse() * to
			# Yaw about the model's own up, then pitch about its own right: two axes, in
			# that order, so a look cannot tilt the head sideways (a roll would be a third
			# and nothing here asks for one).
			var yaw := clampf(atan2(-local.x, -local.z), -HEAD_YAW_LIMIT, HEAD_YAW_LIMIT)
			var pitch := clampf(atan2(local.y, Vector2(local.x, local.z).length()),
				-HEAD_PITCH_LIMIT, HEAD_PITCH_LIMIT)
			want = Quaternion(Vector3.UP, yaw) * Quaternion(Vector3.RIGHT, pitch)
	_turn_head(want, HEAD_DRAW_EASE if _has_look else HEAD_REST_EASE)


## One frame's worth of neck. The STEP is the tick's: at most HEAD_TURN_PER_TICK per 20 Hz
## tick, about the shortest arc to `want`, which is the game's own limit for a mob's head.
## The drawn quaternion then eases onto that step every frame, so the turn is a turn at 20
## steps a second drawn smoothly rather than a flat crawl at the display's rate.
func _turn_head(want: Quaternion, ease_seconds: float) -> void:
	_head_accum += _head_delta
	var steps := 0
	while _head_accum >= HEAD_STEP_SECONDS:
		_head_accum -= HEAD_STEP_SECONDS
		steps += 1
	if steps > 0:
		var gap := _step_q.angle_to(want)
		var step := HEAD_TURN_PER_TICK * float(steps)
		_step_q = want if gap <= step or gap < 0.0001 else _step_q.slerp(want, step / gap)
	_head.quaternion = _head.quaternion.slerp(
		_step_q, 1.0 - exp(-_head_delta / ease_seconds))


## Eleven surfaces -> six hung parts, each its own joint.
##
## A part is a MeshInstance3D whose vertices are moved so its OWN pivot is the node's
## origin, standing at that pivot: turning the node then swings the box about the joint
## instead of about the model's feet (which is what a whole-mesh `rotation` does). The
## MESHES are the rig's and are shared (see `_rig`): the node is the body's, because the
## clips turn it.
func _build_rig() -> void:
	if source_mesh == null:
		push_error("goblin_model: no source_mesh (the spawn tool hands over Goblin.obj)")
		return
	var rig := _rig()
	for part in rig:
		var entry: Dictionary = rig[part]
		var mi := MeshInstance3D.new()
		mi.name = part
		mi.mesh = entry["mesh"]
		mi.position = entry["pivot"]
		add_child(mi)


## The rig every goblin of one source mesh draws: part name -> {mesh, pivot}.
##
## Split ONCE. Splitting the obj is eleven surface reads, six vertex rewrites and six mesh
## uploads, and every goblin draws the same six boxes -- built per body, a hundred goblins paid
## for it a hundred times and held a hundred copies of the same 1.1 KB of geometry, which also
## means no two bodies shared a mesh RID and the renderer could not batch any of them
## (Forward+ instances MeshInstance3Ds that share BOTH a mesh and a material).
##
## Keyed by the source mesh, which is kept alive by the entry: an instance id can be reused
## once the object it named is freed, and this table must not answer a new mesh with an old rig.
## The key also carries this class (`_cache_kind()`): the split is a per-class override, so two
## models that wore one mesh must not share the first class's parts.
static var _rig_cache := {}


## This class's own identity in the two caches: the surface split and the skin are the class's
## (they are what a second mob overrides), so the source mesh alone is not a rig's identity.
func _cache_kind() -> String:
	var script: Script = get_script()
	return script.resource_path if script != null else ""


## The shared rig for this body's source mesh, built on first use.
func _rig() -> Dictionary:
	if source_mesh == null:
		return {}
	var key := "%d|%s" % [source_mesh.get_instance_id(), _cache_kind()]
	if _rig_cache.has(key):
		return _rig_cache[key]["parts"]
	var parts := {}
	var split := _part_surfaces()
	var joints := _joint_surfaces()
	for part in split:
		var surfaces: Array = split[part]
		if _surfaces_box(surfaces).size == Vector3.ZERO:
			continue
		# The joint comes from the part's own box, or from the boxes named in
		# `_joint_surfaces()` when something rides on the part.
		var joint: Array = joints.get(part, surfaces)
		var pivot := _part_pivot(part, _surfaces_box(joint))
		parts[part] = {"mesh": _part_mesh(surfaces, pivot), "pivot": pivot}
	_rig_cache[key] = {"source": source_mesh, "parts": parts}
	return parts


## Hand the body's six meshes to the shared batch, and stop drawing them as six
## MeshInstance3Ds of their own.
##
## The NODES stay: the clips turn them, the grip maths reads their boxes and a probe reads
## their meshes. They are simply not what is drawn -- each part is drawn at its node's world
## transform, so the walk, the idle, the head's turn and the body's yaw all still arrive.
##
## A body with no world-light material (a preview in a SubViewport) keeps its own
## MeshInstance3Ds: it is one body, and it has no world uniform to share.
func _init_batch() -> void:
	# The no-batch control arm. It is for probes that need the rig as ordinary scene
	# nodes (probe_goblin's inspection checks the tree under the pose); the game never
	# sets it. The batch's part/mesh controls are FARLANDS_BATCH_PARTS/_MESH.
	if OS.get_environment("FARLANDS_BATCH_FRAME") == "0":
		return
	if _body_material == null or _body_meshes.is_empty():
		return
	var branch := _branch()
	if branch.is_empty():
		return
	var node: Node3D = branch["node"]
	_batch = node
	_batch_material = branch["material"]
	var meshes := _part_meshes()
	_batch_slot = int(node.call("register", meshes, _batch_material))
	if _batch_slot < 0:
		return
	# The batch's own part order, resolved ONCE: this body's nodes in the order the six
	# MultiMeshes were built in, so a frame writes an array rather than a name per part.
	_batch_nodes.clear()
	# By NAME, off `_body_meshes` -- the nodes the batch is replacing, and the ones the named
	# fallback writes. `find_child` was wrong here: an arm is not a direct child of the model, so
	# it resolved nothing, appended only the parts it found and left every later part shifted by
	# one (the head's transform drawn where the torso's belongs, 0.56 blocks high --
	# probes/probe_goblin_drawcalls.gd caught it).
	var by_name := {}
	for mi in _body_meshes:
		by_name[String(mi.name)] = mi
	for part in node.call("part_order"):
		var node_part := by_name.get(String(part)) as Node3D
		if node_part != null:
			_batch_nodes.append(node_part)
	# The batch reads this body's parts and its light off these once a frame, in one call for the
	# whole crowd; it cannot be handed them at `register`, because the part order it is written in
	# exists only from that first registration on.
	node.call("set_slot_body", _batch_slot, self, _batch_nodes)
	# The crowd's pose, baked once per rig and composed natively every frame after that
	# (`Bodies.pose_crowd`): the tables are in the BATCH's part order, because the pass writes node
	# `p` from table part `p`, and the batch is what calls it.
	_bake_pose_tables(node.call("part_order"))
	if _pose_native:
		# What moves this body, resolved HERE and handed over: the pass reads its velocity every
		# frame and must not walk the scene asking `has_method` a hundred times a frame.
		_speed_owner = _resolve_speed_owner()
		_speed_owner_resolved = true
		node.call("set_slot_owner", _batch_slot, _speed_owner)
		# Every number the frame pass uses: the walk's four, the light's three and the feed
		# interval come from the native body itself, so there is one copy of them; the neck's
		# five and the two hand field names are this goblin's own. The pass reads them from here.
		var timing := batch_timing()
		timing["head_yaw"] = HEAD_YAW_LIMIT
		timing["head_pitch"] = HEAD_PITCH_LIMIT
		timing["head_turn"] = HEAD_TURN_PER_TICK
		timing["head_step"] = HEAD_STEP_SECONDS
		timing["head_ease"] = HEAD_DRAW_EASE
		timing["off_field"] = HAND_FIELD_OFF
		timing["main_field"] = HAND_FIELD_MAIN
		timing["pose_seconds"] = _pose_seconds()
		timing["body_seconds"] = _body_seconds()
		node.call("set_pose_rig", _pose_rig, timing, _chunk_manager)
		# And with that, the frame is the batch's -- unless this build's extension predates the
		# call, in which case the body keeps easing its light and advancing its clocks itself.
		_native_frame = bool(node.call("frames_natively"))
		if _native_frame:
			# Nothing per frame is this body's any more: the pass has the clocks, the light, the
			# neck, the stand-ins and the hand lights, and it calls `_process` back for the states
			# that are not a per-frame fact (`_scripted_frame`).
			#
			# `_native_posed` is what the pass reads to know the frame is ITS to write, and it used
			# to be set by `_process` every frame -- which is now off, so it is set here, once, or
			# every body after the first frame is skipped silently (probe_goblin_drawcalls caught it:
			# a leg that never turned and a light stuck at zero).
			_native_posed = true
			set_process(false)
			# The clips and the tree go with the limbs the batch is about to free. A mixer whose
			# tracks name a node that is gone does not fail quietly: it logs "couldn't resolve
			# track" once per track, per clip, per body -- five lines a goblin, three times, so
			# fifteen a body and fifteen hundred at a hundred -- and then plays nothing anyway,
			# because there is nothing left for it to turn. `_animate_body` returns at
			# `_native_frame` BEFORE it looks for a tree, and the native pass poses this body, so
			# the pair is dead weight the moment the slot is taken.
			if _tree != null:
				remove_child(_tree)
				_tree.free()
				_tree = null
			if _clip_player != null:
				remove_child(_clip_player)
				_clip_player.free()
				_clip_player = null
			_push_batch_hands()
			_free_part_meshes()
			_free_part_nodes()
	for mi in _body_meshes:
		# NOT `visible = false`: a hand item now hangs under its ARM (PlayerModel::_hand_parent), and
		# visibility is inherited, so hiding the arm would hide the torch with it. `layers` is not
		# inherited, so a part on no layer draws nothing -- the crowd's MultiMeshes are what draw the
		# body -- while anything parented under it still does.
		mi.layers = 0


## Take a batched body's part NODES out of the scene graph: the rig stops existing as scene objects
## and becomes six transforms the native pass writes and the native draw reads.
##
## The pose pass writes a part's ROTATION and nothing else -- the offset is the rig's own and never
## changes -- so a part outside the tree keeps a MODEL-SPACE transform, and `Bodies.draw_crowd`
## composes the body's with it, one multiply where a child would have walked a parent chain.
## `body_pose_frame` does the same for the head's look. That is the whole trick: the node was only
## ever a place to keep a quaternion and a rig offset, and both survive without it.
##
## EVERY batched body does this, because no hand is filled yet when the batch is set up: the hands
## are read off the body by `_sync_offhand` / `_sync_main_hand`, which first run afterwards. (The
## guard below on `_offhand` / `_main_hand_item` is therefore always true at that moment; it is kept
## for a body whose hand somehow is filled.) A hand item hangs under its ARM and a part out of the
## tree draws nothing, so a body whose hand fills gets just that one arm back (`_restore_part`, from
## `hold_offhand` / `hold_main`): the nodes of the bodies holding something are the only ones that
## pay for being nodes. `FARLANDS_BATCH_PARTS=0` keeps every part in the tree, the control arm.
var _node_free := false
## Where each freed part came from -- part node -> [its holder, its local transform there] -- so
## `_restore_part` can put one back exactly where the rig had it.
var _freed_home := {}
## The meshes `_free_part_meshes` took off the two arms a hand can fill (part name -> mesh): a held
## item's seat is measured off its arm's mesh, so the arm has to have one again.
var _arm_meshes := {}


func _free_part_nodes() -> void:
	if OS.get_environment("FARLANDS_BATCH_PARTS") == "0":
		return
	if _node_free or not _native_frame:
		return
	if _batch == null or not is_instance_valid(_batch) or not _batch.call("draws_natively"):
		return
	if not _offhand.is_empty() or not _main_hand_item.is_empty():
		return
	_node_free = true
	# Rebased FIRST, all of them: a part can be nested under another (an arm under a shoulder), so
	# its own transform is not in the model's frame until it is moved into it. Then each leaves its
	# holder, which is what makes that frame its local transform.
	var into_model: Transform3D = (self as Node3D).global_transform.affine_inverse()
	var rebased := {}
	for mi in _body_meshes:
		rebased[mi] = into_model * mi.global_transform
	for mi in _body_meshes:
		var holder: Node = mi.get_parent()
		if holder != null:
			_freed_home[mi] = [holder, mi.transform]
		mi.transform = rebased[mi]
		if holder != null:
			holder.remove_child(mi)


## Put one freed part back in the tree, where the rig had it, because a hand is about to be filled
## and the item hangs under that arm. Rare -- once per item picked up or torch rolled -- and a
## no-op for a body whose nodes were never freed or whose part is already back.
##
## The native pass is written for this: it checks `get_parent()` per PART every frame, writing a
## part that is in a tree on the node and reading its world transform off the node, so one arm
## standing back in the tree while its body's other parts stay loose is a state it already handles.
func _restore_part(part_name: String) -> void:
	for mi in _body_meshes:
		if String(mi.name) != part_name:
			continue
		if _arm_meshes.has(part_name) and mi.mesh == null:
			mi.mesh = _arm_meshes[part_name]
		if not _freed_home.has(mi):
			return
		var home: Array = _freed_home[mi]
		_freed_home.erase(mi)
		var holder := home[0] as Node
		if holder == null or not is_instance_valid(holder) or mi.get_parent() != null:
			return
		# A holder that is itself a freed part comes back first, or the arm would hang from a node
		# that is not in the tree.
		if holder is MeshInstance3D and _freed_home.has(holder):
			_restore_part(String(holder.name))
		holder.add_child(mi)
		mi.transform = home[1]
		return


## A hand is being filled: its arm comes back first (see `_restore_part`), then the base seats the
## item. An empty hand needs nothing.
func hold_offhand(arm_name: String, id: int, facing := 1.0) -> void:
	if id > 0:
		_restore_part(arm_name)
	super.seat_offhand(arm_name, id, facing)


func hold_main(arm_name: String, id: int, facing := 1.0) -> void:
	if id > 0:
		_restore_part(arm_name)
	super.seat_main(arm_name, id, facing)


## Free a batched body's part MESHES, keeping the part NODES.
##
## The nodes are what the pose writes and what `Bodies.draw_crowd` reads the world transform from,
## and the arm is what a torch hangs under, so they stay. The MESH is only what this body would draw
## itself, and the batch draws instead -- and `mesh = null` is what removes the engine's render
## instance for it. Taking the node out of the tree does NOT: a detach left all 588 of them allocated
## (`docs/mob-plan.md` item 30). `FARLANDS_BATCH_MESH=0` keeps them, which is the control arm.
##
## ON by default: 1.2-1.3 ms of a 98-body crowd's frame, measured in both orders (7.66/7.61 intact
## against 6.36/6.40 freed), with the draw calls falling 340 -> 316 and the GPU time UNMOVED -- this
## is CPU-side instance bookkeeping, not drawn pixels. Nothing about the pose, the light or the hands
## is touched: those read the NODES, which stay. `FARLANDS_BATCH_MESH=0` is the meshes-kept arm.
func _free_part_meshes() -> void:
	if OS.get_environment("FARLANDS_BATCH_MESH") == "0":
		return
	if _batch == null or not is_instance_valid(_batch) or not _batch.call("draws_natively"):
		return  # nothing draws these parts otherwise: a fallback build keeps its meshes
	for mi in _body_meshes:
		# The two arms a hand can fill keep a reference, so `_restore_part` can give one back.
		var part := String(mi.name)
		if (part == OFFHAND_ARM or part == MAIN_ARM) and mi.mesh != null:
			_arm_meshes[part] = mi.mesh
		mi.mesh = null


## Hand this body's stand-ins and its two hands' nodes to its batch (`_native_frame`'s pass needs
## them every frame and none of them moves except when a hand changes): the pairs the frame copies
## and the four nodes whose `item_light` and materials it owns.
func _push_batch_hands() -> void:
	if _batch_slot < 0 or _batch == null or not is_instance_valid(_batch):
		return
	var off_item: Node = _offhand.get("item") if not _offhand.is_empty() else null
	var off_material: Material = _offhand.get("material") if not _offhand.is_empty() else null
	var main_item: Node = _main_hand_item.get("item") if not _main_hand_item.is_empty() else null
	var main_material: Material = _main_hand_item.get("material") if not _main_hand_item.is_empty() else null
	_batch.call("set_slot_hands", _batch_slot, off_item, off_material, main_item, main_material)


## How often a batched body's PART quaternions are written, in seconds: 0 is every frame, which is
## what a body did before the rate existed. It is 150 Hz -- a write every three or four frames at
## five hundred-odd fps, some 130 a second -- because 30 Hz (what 70f437f shipped, half a body's
## frame) holds a limb still for eight frames and then moves it a 33 ms step: a crowd makes that
## easier to notice, it does not cause it.
##
## This number also sets the HEAVY PASS's rate, and the pass owns the NECK: the neck is written as
## it is solved, not on the per-part clock the limbs use, so it used to move every frame and then
## moved at `body_seconds` once that existed. A head tracking a moving target jumped 3.4 degrees a
## write at 30 Hz, 1.1 at 150, and 0.3 with every-frame writes -- which is the whole of the head
## reading worse since the stagger. `FARLANDS_POSE_SECONDS` measures another rate without a
## rebuild, `FARLANDS_POSE_SECONDS=0` puts the every-frame writes back, and `FARLANDS_BODY_SECONDS`
## moves the whole pass (head included) the same way; both must be unset to see this constant.
const POSE_SECONDS := 1.0 / 150.0


## How often the crowd's heavy per-body pass runs (`Bodies.crowd_frame`'s `body_seconds`): the same
## 150 Hz as the limbs, staggered per slot. `FARLANDS_BODY_SECONDS=0` restores every-frame, so one
## build can be A/B'd against itself.
func _body_seconds() -> float:
	var override := OS.get_environment("FARLANDS_BODY_SECONDS")
	if not override.is_empty():
		return maxf(float(override), 0.0)
	return POSE_SECONDS


func _pose_seconds() -> float:
	var override := OS.get_environment("FARLANDS_POSE_SECONDS")
	if not override.is_empty():
		return maxf(float(override), 0.0)
	return POSE_SECONDS


## This body's branch of the batch, made on first use under the ROOT at identity: the
## transforms it is handed are world transforms. One node and one material per (class, source
## mesh) -- a mob's split and skin are its class's -- so every mob's crowd is instanced
## together without sharing another mob's boxes or material.
func _branch() -> Dictionary:
	if source_mesh == null:
		return {}
	# Per class as well as per mesh: the branch's material wears this class's skin, so a second
	# mob's crowd must not be drawn with the first one's picture.
	var key := "%d|%s" % [source_mesh.get_instance_id(), _cache_kind()]
	var cached: Dictionary = _branch_cache.get(key, {})
	if not cached.is_empty() and is_instance_valid(cached["node"]):
		return cached
	var tree := get_tree()
	if tree == null or tree.root == null:
		return {}
	var node := Node3D.new()
	node.name = "BodyBatch"
	node.set_script(BodyBatch)
	tree.root.add_child(node)
	# One batch per source mesh now, so the debug screen and probes find them all by group
	# rather than by name (the second one is auto-renamed BodyBatch2).
	node.add_to_group("body_batch")
	var material := ShaderMaterial.new()
	material.shader = BATCH_SHADER
	material.set_shader_parameter("albedo_texture", _skin_albedo())
	# Closed opaque boxes: there is no sprite texel here to cut away.
	material.set_shader_parameter("alpha_scissor", 0.0)
	var entry := {"source": source_mesh, "node": node, "material": material}
	_branch_cache[key] = entry
	return entry


## Every part's mesh, by part name -- what the batch builds its six MultiMeshes from.
func _part_meshes() -> Dictionary:
	var meshes := {}
	for mi in _body_meshes:
		if mi.mesh != null:
			meshes[String(mi.name)] = mi.mesh
	return meshes


## This body's six parts into its slot: after the clips have turned them (the tree runs at
## TREE_PRIORITY, before this) and after the light has been eased (super._process).
func _push_batch() -> void:
	if _batch_slot < 0 or _batch == null or not is_instance_valid(_batch):
		return
	# Once a frame for the whole crowd, not once per body (feed_material dedupes by frame).
	feed_material(_batch_material)
	# The batch draws the whole crowd in one pass of its own (body_batch._process): a body has
	# nothing left to push, which is the point of it.
	if _batch.call("draws_natively"):
		return
	# An extension older than this script: one call, no part names, no lookups (see
	# body_batch.write_parts). A body whose rig did not resolve a node per part falls back to the
	# named form rather than drawing nothing.
	if _batch_nodes.size() == _body_meshes.size():
		_batch.call("write_parts", _batch_slot, _batch_nodes, _body_light)
		return
	for mi in _body_meshes:
		_batch.call("write", _batch_slot, String(mi.name), mi.global_transform, _body_light)


## Out of the crowd: the slot goes back, and nothing is drawn where this body was.
func _exit_tree() -> void:
	if _batch_slot >= 0 and _batch != null and is_instance_valid(_batch):
		_batch.call("unregister", _batch_slot)
	_batch_slot = -1
	native_exit_tree()


## The arms are drawn by the batch, so a hand item cannot hang from one: it would vanish with
## the node that is no longer drawn (the native `PlayerModel`'s `_hand_parent` stands a node in for it).
func _arms_are_batched() -> bool:
	return _batch_slot >= 0


## The material each mob's body is drawn with, made once PER SKIN.
##
## Shared on purpose, and it is the other half of what lets a crowd batch: Forward+ instances
## MeshInstance3Ds that share BOTH a mesh and a material, so one material RID for every body of
## one mob is one instanced draw per part instead of eleven per body. Nothing about a mob's look
## is per-body -- a skin is the same picture on all of them -- and the light each one is seen in
## is the `item_light` INSTANCE uniform, which is per MeshInstance3D rather than per material, so
## sharing costs nothing (docs/rendering-notes.md). The key is the skin, so a zombie does not
## wear a goblin's picture through a cache built for it.
##
## The player's own body does NOT share this: its skin is repaintable.
static var _body_material_cache := {}


func _make_body_material() -> ShaderMaterial:
	var skin := _skin_albedo()
	var key := skin.get_instance_id() if skin != null else 0
	var cached: ShaderMaterial = _body_material_cache.get(key)
	if cached == null:
		cached = super.make_body_material_base()
		_body_material_cache[key] = cached
	return cached


## The union of some of the source mesh's surfaces, in the mesh's own space.
func _surfaces_box(surfaces: Array) -> AABB:
	var box := AABB()
	var any := false
	for s in surfaces:
		if s < 0 or s >= source_mesh.get_surface_count():
			continue
		var arrays := source_mesh.surface_get_arrays(s)
		var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		for v in verts:
			box = AABB(v, Vector3.ZERO) if not any else box.expand(v)
			any = true
	return box


## Where a part hangs from, read off its own box so a re-modelled goblin keeps its
## joints: a leg turns at the top of its box (the hip), an arm at the top on the side
## the torso is (the shoulder -- the goblin's arms hang OUTSIDE its torso, so the inner
## edge is the body's side), and the torso and head at their own bottom centre -- for the
## head that is the neck, because its box is the head and not its chin or its nose
## (see PART_JOINT_SURFACES).
func _part_pivot(part: String, box: AABB) -> Vector3:
	var centre := box.get_center()
	match part:
		"leg", "leg2":
			return Vector3(centre.x, box.end.y, centre.z)
		"arm":
			return Vector3(box.end.x, box.end.y, centre.z)
		"arm2":
			return Vector3(box.position.x, box.end.y, centre.z)
		_:
			return Vector3(centre.x, box.position.y, centre.z)


## One part's surfaces as ONE surface of its own, with the pivot taken out of its vertices
## so the node can stand AT the pivot. Nothing else changes: the normals, tangents and uvs are
## the obj's, which is what keeps the texture where it was drawn.
##
## The part's source surfaces are MERGED rather than added one per source surface, and that is
## most of the body's draw calls: a mesh draws once per surface, so the head -- six boxes, the
## ears, chin and nose riding on it -- was six draws and a goblin eleven. Merged, a goblin is
## six, and six shared meshes is what the renderer can instance (docs/rendering-notes.md).
## Merging is an append per attribute plus the running vertex offset on the indices; no vertex,
## normal or uv is touched beyond the pivot subtraction every part gets.
func _part_mesh(surfaces: Array, pivot: Vector3) -> ArrayMesh:
	var out := ArrayMesh.new()
	out.resource_name = "goblin_part"
	var pieces: Array = []
	var have := {Mesh.ARRAY_NORMAL: true, Mesh.ARRAY_TANGENT: true, Mesh.ARRAY_TEX_UV: true}
	for s in surfaces:
		if s < 0 or s >= source_mesh.get_surface_count():
			continue
		var arrays := source_mesh.surface_get_arrays(s)
		if arrays[Mesh.ARRAY_VERTEX] == null:
			continue
		var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		for i in verts.size():
			verts[i] -= pivot
		arrays[Mesh.ARRAY_VERTEX] = verts
		# An attribute only some of the part's boxes carry cannot be merged: it would have
		# to be invented for the others, which is a guess about their shading.
		for kind in have:
			if arrays[kind] == null:
				have[kind] = false
		pieces.append(arrays)
	if pieces.is_empty():
		return out
	var merged := []
	merged.resize(Mesh.ARRAY_MAX)
	var verts_out := PackedVector3Array()
	var normals_out := PackedVector3Array()
	var tangents_out := PackedFloat32Array()
	var uvs_out := PackedVector2Array()
	var indices_out := PackedInt32Array()
	var offset := 0
	for arrays in pieces:
		var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		verts_out.append_array(verts)
		if have[Mesh.ARRAY_NORMAL]:
			var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
			normals_out.append_array(normals)
		if have[Mesh.ARRAY_TANGENT]:
			var tangents: PackedFloat32Array = arrays[Mesh.ARRAY_TANGENT]
			tangents_out.append_array(tangents)
		if have[Mesh.ARRAY_TEX_UV]:
			var uvs: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
			uvs_out.append_array(uvs)
		var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
		if indices.is_empty():
			# A non-indexed box, appended as its own triangle list.
			indices.resize(verts.size())
			for i in verts.size():
				indices[i] = i
		for i in indices.size():
			indices[i] += offset
		indices_out.append_array(indices)
		offset += verts.size()
	merged[Mesh.ARRAY_VERTEX] = verts_out
	merged[Mesh.ARRAY_INDEX] = indices_out
	if have[Mesh.ARRAY_NORMAL]:
		merged[Mesh.ARRAY_NORMAL] = normals_out
	if have[Mesh.ARRAY_TANGENT]:
		merged[Mesh.ARRAY_TANGENT] = tangents_out
	if have[Mesh.ARRAY_TEX_UV]:
		merged[Mesh.ARRAY_TEX_UV] = uvs_out
	out.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, merged)
	return out
