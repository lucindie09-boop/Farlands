extends Node3D
## One MultiMesh per rig part, drawn for every body of that rig at once.
##
## Forward+ DOES instance MeshInstance3D nodes that share a mesh and a material, and that is
## what makes a crowd of goblins cheap at all -- but only up to a batch's own limit. Past it the
## renderer starts another draw, and a hundred goblins measure ~30 draws instead of six, with no
## project setting to raise it (probes/probe_goblin_drawcalls.gd counts it: ten bodies are one
## draw per part, a hundred are five). A MultiMesh has no such ladder: one draw per part,
## however many bodies, which is the "flat with the crowd" the body is meant to cost.
##
## What that buys and what it costs:
##
##   - one draw per part, whatever the count, and `visible_instance_count` trims the tail;
##   - NO per-instance frustum culling: the batch is culled as one AABB, so a goblin behind the
##     camera is still submitted (its triangles are depth-rejected, but they are walked);
##   - no instance uniforms: each body's cell light rides the per-instance CUSTOM DATA, read by
##     assets/shaders/body_batch.gdshader (docs/rendering-notes.md). `item_light` is still per
##     body -- a body is lit by the cell it stands in -- it just arrives a different way.
##
## A body registers once and takes a slot: this node owns the buffers and the slots, not the
## bodies. It is parented to the root, at identity, because the instance transforms are WORLD
## transforms -- a batch under any node with a transform would draw the crowd somewhere else.
##
## WHO WRITES THE BUFFERS. A MultiMesh's buffer is per PART, not per body, so the whole crowd is
## one write per part: `_process` hands the slots to `Bodies.draw_crowd` (src/godot_bindings/
## bodies.cpp), which reads each live body's part transforms and its eased light and uploads six
## buffers -- six native calls a frame for any crowd. Before it, every body wrote its own six
## parts (six GDScript-to-native calls each, a hundred bodies a frame, ~1,200 dispatches for what
## arrives as six uploads) and a probe's frame showed the crowd costing 61 us a body.
##
## `write_parts` is still here for two callers: a build without that binding (an extension older
## than this script, which is what `draws_natively` reports) falls back to it, and a probe reads
## a slot back by part NAME through `write`/`read_*`.
##
## Only a MOB's body is batched: the player's own body is one instance, and the crowd is the
## problem.

## Instance slots grown at a time. `instance_count` is a high-water mark that reallocates the
## buffers, so it is grown in steps rather than per body; `visible_instance_count` is what the
## frame actually draws.
const SLOT_CHUNK := 32

## Part name -> the MultiMeshInstance3D drawing it. Empty until the first body registers, and
## then the rig is FIXED: a batch belongs to one rig and one material.
var _parts: Dictionary = {}
## The same parts in the order they were built, for the one call a body makes per frame
## (`write_parts`): a body's nodes are handed over in THIS order, so a frame costs no part name,
## no String and no dictionary lookup.
var _order: Array[String] = []
var _draw: Array[MultiMeshInstance3D] = []
var _material: Material = null
## Slots handed out: `_used` is one past the highest, and `_free` is the holes below it.
var _used := 0
# The crowd's own frame cost, accumulated for the debug screen (see get_crowd_clock).
var _crowd_us := 0
var _crowd_frames := 0
var _free: Array[int] = []
var _capacity := 0
## One model per slot, null where the slot is free: `Bodies.draw_crowd` reads each body's own
## `_body_light` off it rather than being handed the light once per body per frame.
var _slot_model: Array = []
## The slots' part nodes, FLAT: slot `i`'s part `p` is at `i * _draw.size() + p`, null for a free
## slot or a part the body does not have (a null draws nothing, which is what those mean).
var _slot_nodes: Array = []
## Whether `Bodies.draw_crowd` exists in this build: an extension older than this script answers
## no, and the body's own per-part writes stay the path.
var _native := false


func _ready() -> void:
	# After every body's own `_process`: the draw reads the transforms and the light this frame
	# put there, not last frame's.
	process_priority = 1000
	_native = ClassDB.class_has_method("Bodies", "draw_crowd")


## A slot for one body, drawing the rig `meshes` (part name -> ArrayMesh) with `material`.
## The first registration builds the six MultiMeshInstance3Ds; every later one takes a slot.
func register(meshes: Dictionary, material: Material) -> int:
	if _parts.is_empty():
		_material = material
		for part in meshes:
			var multi := MultiMesh.new()
			# ORDER MATTERS: these describe the buffers, and `instance_count` is what allocates
			# them. Set afterwards, they would be ignored.
			multi.transform_format = MultiMesh.TRANSFORM_3D
			# The per-instance light rides this: a MultiMesh has no instance uniforms, so
			# `INSTANCE_CUSTOM` is where a body's cell light goes.
			multi.use_custom_data = true
			multi.mesh = meshes[part]
			var drawn := MultiMeshInstance3D.new()
			drawn.name = String(part)
			drawn.multimesh = multi
			drawn.material_override = material
			# No shadow pass: this project draws the sun's shadow map off, and a crowd's
			# bounds are what its one culling test uses.
			drawn.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			add_child(drawn)
			_parts[part] = drawn
			_order.append(String(part))
			_draw.append(drawn)
	var slot := _used
	if not _free.is_empty():
		slot = _free.pop_back()
	else:
		_used += 1
		_ensure_capacity(_used)
	_blank(slot)
	return slot


## The body in a slot, registered after its part nodes are known (`register` cannot be handed
## them: the batch's part order exists only from its first registration on).
func set_slot_body(slot: int, model: Node3D, nodes: Array) -> void:
	var parts := _draw.size()
	if slot < 0 or slot >= _slot_model.size():
		return
	_slot_model[slot] = model
	if slot < _slot_owner.size():
		_slot_owner[slot] = null
	for p in parts:
		_slot_nodes[slot * parts + p] = nodes[p] if p < nodes.size() else null


## Whether this batch draws the crowd itself, once a frame (`draws_natively`): a body that hears
## yes must not write its own parts, and one that hears no must.
func draws_natively() -> bool:
	return _native


## The crowd, drawn: one call, one buffer upload per part, whatever the count.
## The rig whose pose tables the crowd is composed from, or empty when the bodies pose themselves
## with their own trees (`player_model._animate_body`).
var _pose_rig := ""
## Whatever answers `get_velocity` for a slot's body, resolved by the body once at register: the
## whole of a body's frame is native now (`Bodies.crowd_frame`), and this is the one thing in it
## the pass cannot find for itself.
var _slot_owner: Array = []
## The body script's own tuning and state names, handed over rather than copied -- every number
## `crowd_frame` uses comes from here (see its header): delta (updated each frame), the walk's four,
## the light's three, the neck's five, the two hand field names and the feed's interval.
var _pose_options: Dictionary = {}
## One slot's hands, FLAT, 4 entries a slot: the offhand item and its material, then the main
## hand's. The frame pass writes `item_light` to the items and the body feeds the materials.
var _slot_hands: Array = []

## The world's cells, for the light a body is seen in. Null where there is none (a preview).
var _chunks: Node = null
## Whether `Bodies.crowd_frame` exists in this build: without it a body keeps driving its own
## light and clocks in GDScript and this only composes the pose.
var _frame_native := false
## This frame's delta, for the one call `_process` makes.
var _delta := 0.0


func set_pose_rig(rig: String, options: Dictionary = {}, chunks: Node = null) -> void:
	_pose_rig = rig
	_pose_options = options
	_chunks = chunks
	# ASKED of the class, not of `_native`: a body hands its rig over during ITS `_ready`, and this
	# batch's own `_ready` -- the one that sets `_native` -- may not have run yet (it is added to the
	# root while the crowd is being built). Reading `_native` here made the whole frame fall back to
	# the script path silently, which `probe_goblin_drawcalls` caught as "0 of 6 parts handed
	# item_light": the pose still worked, because `pose_crowd` is the other call, so only the light
	# gave it away.
	_frame_native = (ClassDB.class_has_method("Bodies", "draw_crowd")
		and ClassDB.class_has_method("Bodies", "crowd_frame"))


## Whether a body's whole frame -- clocks, light, pose -- is this batch's (`crowd_frame`): a body
## that hears yes must not ease its own light or advance its own clocks.
func frames_natively() -> bool:
	return _frame_native


func set_slot_owner(slot: int, who: Node) -> void:
	if slot < 0 or slot >= _slot_owner.size():
		return
	_slot_owner[slot] = who


## A slot's hand items and their materials (which only change when a hand or the rig does), and
## its stand-ins. Registered by the body, not read per frame: a Dictionary lookup per hand per body
## per frame was a large part of what the frame pass exists to remove.
func set_slot_hands(slot: int, off_item: Node, off_material: Material, main_item: Node,
		main_material: Material) -> void:
	if slot < 0 or slot * 4 + 3 >= _slot_hands.size():
		return
	_slot_hands[slot * 4] = off_item
	_slot_hands[slot * 4 + 1] = off_material
	_slot_hands[slot * 4 + 2] = main_item
	_slot_hands[slot * 4 + 3] = main_material



func _process(delta: float) -> void:
	_delta = delta
	if not _native or _used <= 0 or _draw.is_empty():
		return
	# The crowd's own frame, timed from here: the pose call and the draw together are what a body
	# costs this batch, and nothing outside can measure it -- the F3 screen reads this to price the
	# body pass against the goblins' own AI, which is the split that decides what to optimise.
	var started_us := Time.get_ticks_usec()
	var pose_started := started_us
	# The crowd's ONE material gets the world's light model -- the sky's brightness and tint, the
	# player's glow, the moving torches -- once a frame, here. A body's own `_process` used to feed
	# it (`goblin_model._push_batch`), and that is off for a frame-native body, which left the
	# material on the shader's defaults: full-day sky at night, no player glow, and no torch lighting
	# any goblin, whatever the cell light said. The pass's own 10 Hz `_feed_hands` feeds the body
	# material and the hands' and never this one. Only when the frame is native: a body that still
	# runs its own `_process` feeds it (deduped by frame) and would otherwise do it twice. Counted
	# in the pose half of the crowd's clock, which is where it is timed from.
	if _frame_native and _chunks != null and _material != null:
		_chunks.apply_item_lighting(_material)
	# Pose first: the draw reads each part's world transform, and the pose is what puts it there.
	if not _pose_rig.is_empty():
		if _frame_native and not _pose_options.is_empty():
			# A body's whole frame in one call, whatever the count: the walk amount from its
			# velocity, its two clocks, its cell light eased and pushed, and the pose those
			# clocks are a function of. What is left in the body's own `_process` is the head
			# look, the hands' seats (which only run when a hand CHANGES) and the stand-ins.
			_pose_options["delta"] = _delta
			Bodies.crowd_frame(_pose_rig, _slot_nodes, _slot_model, _slot_owner, _slot_hands,
				_chunks, _pose_options, get_instance_id())
		else:
			Bodies.pose_crowd(_pose_rig, _slot_nodes, _slot_model)
	# The id is the key the pose wrote a loose part's quaternion under: the draw composes from that
	# array rather than from a node that is no longer in the tree.
	var draw_started := Time.get_ticks_usec()
	_pose_us += draw_started - pose_started
	Bodies.draw_crowd(_draw, _slot_nodes, _slot_model, get_instance_id())
	var now_us := Time.get_ticks_usec()
	_draw_us += now_us - draw_started
	_crowd_us += now_us - started_us
	_crowd_frames += 1


## The crowd's frame clock, in the shape `ChunkManager.get_process_clock` uses: cumulative, so a
## reader diffs two readings and divides by the frames between them. `total_us` is the pose call
## and the draw together -- the body pass -- over `count` frames that had bodies in them, so a
## frame with an empty crowd is not averaged in as a frame that cost nothing.
var _pose_us := 0
var _draw_us := 0


func get_crowd_clock() -> Dictionary:
	# The two halves apart as well as together: the pose call (an ease, a light, two clocks and the
	# part quaternions) and the draw (the per-part packing and upload) are different costs, and the
	# row that sums them cannot say which one the crowd is paying for.
	return {"total_us": _crowd_us, "count": _crowd_frames,
		"pose_us": _pose_us, "draw_us": _draw_us}


## A body leaving: its slot goes back, and nothing is drawn where it was.
func unregister(slot: int) -> void:
	if slot < 0:
		return
	if slot < _slot_model.size():
		_slot_model[slot] = null
		if slot < _slot_owner.size():
			_slot_owner[slot] = null
		var parts := _draw.size()
		for p in parts:
			_slot_nodes[slot * parts + p] = null
	_blank(slot)
	_free.append(slot)
	while _used > 0 and _free.has(_used - 1):
		_free.erase(_used - 1)
		_used -= 1
	_show()


## One part of one body, this frame: where it is in the world, and the light the body is seen
## in (its eased `item_light` -- rgb block light, a sky light).
func write(slot: int, part: String, where: Transform3D, light: Vector4) -> void:
	var drawn := _parts.get(part) as MultiMeshInstance3D
	if drawn == null:
		return
	var multi: MultiMesh = drawn.multimesh
	if multi == null or slot < 0 or slot >= multi.instance_count:
		return
	multi.set_instance_transform(slot, where)
	multi.set_instance_custom_data(slot, Color(light.x, light.y, light.z, light.w))


## The parts in the order this batch built them. A body maps its own part nodes onto this once,
## at register, and then writes them with `write_parts`.
func part_order() -> Array:
	return _order.duplicate()


## One whole body in one call: every part, at its node's world transform, in the batch's own
## part order.
##
## `write` below is the per-part form and stays -- probes read a slot back by part NAME
## (probe_goblin_drawcalls.gd), and that is what a name is for. This is the frame's hot path:
## what `write` costs per part is a String built from the node's name, a `call` by name and a
## dictionary lookup for the part, and a body writes six parts every frame.
func write_parts(slot: int, nodes: Array, light: Vector4) -> void:
	if slot < 0:
		return
	var custom := Color(light.x, light.y, light.z, light.w)
	for i in mini(_draw.size(), nodes.size()):
		var multi: MultiMesh = _draw[i].multimesh
		if multi == null or slot >= multi.instance_count:
			continue
		var node := nodes[i] as Node3D
		if node == null:
			continue
		multi.set_instance_transform(slot, node.global_transform)
		multi.set_instance_custom_data(slot, custom)


## How many slots this batch has drawn, for a probe that wants to know the crowd's size.
func used_slots() -> int:
	return _used


## The instance transform and custom data the frame is drawing for one body's part, read back
## the way a probe checks that the batch really carries the crowd (and its light).
func read_transform(slot: int, part: String) -> Variant:
	var drawn := _parts.get(part) as MultiMeshInstance3D
	if drawn == null or drawn.multimesh == null:
		return null
	return drawn.multimesh.get_instance_transform(slot)


func read_light(slot: int, part: String) -> Variant:
	var drawn := _parts.get(part) as MultiMeshInstance3D
	if drawn == null or drawn.multimesh == null:
		return null
	return drawn.multimesh.get_instance_custom_data(slot)


## Grow every part's buffer to hold `count` slots. Growing reallocates (and the new slots are
## born at the origin, at full size), so the whole range is blanked here: a body's own write
## then puts its parts where they are, and nothing is drawn twice while it does.
func _ensure_capacity(count: int) -> void:
	if count <= _capacity:
		_show()
		return
	var grown := ceili(float(count) / float(SLOT_CHUNK)) * SLOT_CHUNK
	_slot_model.resize(grown)
	_slot_owner.resize(grown)
	_slot_hands.resize(grown * 4)
	_slot_nodes.resize(grown * _draw.size())
	for part in _parts:
		var drawn := _parts[part] as MultiMeshInstance3D
		drawn.multimesh.instance_count = grown
	_capacity = grown
	for slot in range(0, grown):
		_blank(slot)
	_show()


## A slot that draws nothing: a zero-scaled instance at the origin, whatever is left in the
## rest of its data.
func _blank(slot: int) -> void:
	for part in _parts:
		var drawn := _parts[part] as MultiMeshInstance3D
		var multi: MultiMesh = drawn.multimesh
		if slot < multi.instance_count:
			multi.set_instance_transform(slot, Transform3D(Basis().scaled(Vector3.ZERO),
				Vector3.ZERO))
			multi.set_instance_custom_data(slot, Color(0.0, 0.0, 0.0, 0.0))


func _show() -> void:
	for part in _parts:
		var drawn := _parts[part] as MultiMeshInstance3D
		drawn.multimesh.visible_instance_count = _used
