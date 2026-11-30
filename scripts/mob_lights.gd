extends Node3D
## The moving lights the world draws besides the player's glow: the torches a goblin carries,
## in EITHER hand -- the one it spawned with in its offhand, and the one in its main hand (an
## item a loot run is inspecting for three seconds, or a torch it decided to keep).
##
## It does not light anything itself. Every frame it picks the nearest torch-bearers to the
## camera and hands `ChunkManager.set_entity_lights` their DRAWN positions and item ids; the
## C++ side resolves each id through `ItemRegistry` (level/15 is the intensity, the item's
## `light` colour is the tint) and pushes the set to the terrain, the water and every item
## and body material. See docs/rendering-notes.md for the stack.
##
## It is a shader glow and NOT a block in the light grid, on purpose: a light that moves
## every frame cannot be marched through the chunk map, which is why the player's own light
## stopped doing that (src/world/player_light.hpp). Its known limit is that the glow is not
## occluded -- a torch behind a wall lights the near face of it -- and that is written down
## rather than solved with a raycast per light.
##
## `process_priority` is negative so this runs before the bodies' own `_process`: a body
## re-feeds its material from the lighting the C++ side has cached, so the cache has to be
## this frame's first.

## The cap is the shaders' own array length (`MAX_ENTITY_LIGHTS` in the two voxel shaders,
## the item include, and render/entity_lights.hpp): the nearest this many are drawn and the
## rest are not.
const MAX_ENTITY_LIGHTS := 4
## How far a light reaches, in blocks: the shaders' `entity_light_radius` default, which the
## C++ side pushes over (render/entity_lights.hpp) -- half the torch's level, the same rule the
## player's glow takes half of, so a torch lights the same pool in either hand. It is also the
## sphere the visibility test below uses, so the two agree by construction.
const ENTITY_LIGHT_RADIUS := 7.0
## The frustum is fetched ONCE a frame and the sphere tested against its planes: the old test
## asked `Camera3D.is_position_in_frustum` seven times a carrier (the centre and six points on the
## sphere's axes), and the engine rebuilds the projection's planes behind each of those calls.
## Before every goblin's (Node's own is 0).
const GATHER_PRIORITY := -10
## How often the crowd is rescanned for hand ids, in seconds. A carrier is a body with something in
## a hand, which changes on a spawn, a loot take, an inspection or a drop -- not on a frame. The
## scan is the expensive half (a field read a body, two hundred a crowd), so it runs at 10 Hz and
## the per-frame loop walks the ~25 carriers it found instead of all hundred bodies.
##
## Throttling is right HERE and was wrong for the sleep test (docs/mob-plan.md item 32): nothing
## downstream depends on how often this runs -- only on the set it produces -- so a slower scan
## costs latency, not a different result. A spawned torch is exact (a spawn invalidates the list),
## and the only late case is a main-hand item taken during an inspection, about 3 s long.
const RESCAN_SECONDS := 0.1
## How often the gather and its push run, in Hz. A torch's drawn position moves about 3 cm in 8 ms
## at a goblin's speed, so sampling it at this rate is indistinguishable from sampling it per frame --
## and the row is a per-RENDER-frame average, so a throttled pass shows its true share of a frame.
## The cost turned out to be in this gather, not in the push the comment here used to blame (the
## push reads 0.000 ms now that it is clocked apart): the throttle is a blunt tool that works, on a
## loop that would have been better made cheaper than resampled (docs/mob-plan.md item 34).
const LIGHT_HZ := 120.0
## The one method this node calls, as a StringName: `has_method` and `call` each convert a String
## argument at the border, and the name is known.
const SET_ENTITY_LIGHTS := &"set_entity_lights"
## How far a hand can be from its body's origin, in blocks. A carrier is rejected on the BODY's own
## position before `call(at_method)` is spent on it, so this has to be an upper bound: the shoulder
## sits about 1.0 up (the body's own fallback hand point is `global_position + UP`), the arm reaches
## about 0.7 more, and the item's own size adds a little. Two blocks bounds all of that with slack.
## An error here can only make the cheap test REFUSE a light that would have touched the frame, and
## the exact test still runs on the hand itself once it is read.
const HAND_REACH := 2.0

## Where a hand's item id and its drawn position are read: the FIELD `goblin.gd` publishes, the
## getter for a host that publishes only that, and the position method (the DRAWN item, which
## moves with the arm's swing).
## StringNames, not Strings: every one of these is passed to `get`, `has_method` or `call` a
## hundred times a frame (twice a body), and a String argument is converted to a StringName at each
## of those borders -- the trap `SLEEP_CUTOFF_KEY` was for in `goblin.gd` (docs/mob-plan.md item 32).
const HAND_FIELD_MAIN := &"main_hand_item"
const HAND_FIELD_OFF := &"offhand_item"
const GETTER_MAIN := &"get_main_hand_item"
const GETTER_OFF := &"get_offhand_item"
const AT_MAIN := &"get_main_hand_position"
const AT_OFF := &"get_offhand_position"

var _chunk_manager: Node = null
## What was pushed last, so the empty set is pushed ONCE and then left alone. The lights
## themselves move every frame, so this only ever saves the no-torch case.
var _last_positions := PackedVector3Array()
var _last_ids := PackedInt32Array()
var _pushed := false
## The crowd as the last rebuild found it (see _rebuild_bodies).
var _bodies: Array[Node3D] = []
var _bodies_valid := false
## The F3 row's clock, in the shape `MobCrowd.process_usec` and `BodyBatch.get_crowd_clock` use:
## cumulative microseconds and the frames they cover, so a reader diffs two readings and divides.
## Always on, unlike the crowd's buckets: two clock reads a frame is a tenth of a microsecond, and
## the row exists to price a pass that visits every body to discover that only a quarter of them can
## ever carry a torch.
var process_usec := 0
var process_frames := 0
## The gather's own scratch, kept between frames rather than allocated each one: three arrays a
## frame at 480 fps is 1,440 allocations a second for lists that hold at most four entries.
var _positions := PackedVector3Array()
var _ids := PackedInt32Array()
var _away := PackedFloat32Array()
## The bodies that can emit, as the last rescan found them: a body with an id in either hand, and
## the two ids it had. Cached here rather than read per frame: the ids change on a take or a drop,
## not on a frame, and the per-frame read was two field reads a carrier.
var _carriers: Array[Node3D] = []
var _carrier_main := PackedInt32Array()
var _carrier_off := PackedInt32Array()
## Countdown to the next rescan (`RESCAN_SECONDS`).
var _rescan := 0.0
## Countdown to the next gather-and-push (`LIGHT_HZ`).
var _wait := 0.0
## The push's own share of `process_usec`, accumulated the same way: the gather and the push are
## different costs and the F3 row shows both.
var push_usec := 0
## How many carriers the last pass tested against the frustum, and how many passed on their BODY --
## the row's `N/M light spheres in frustum` column. The test is a nine-block sphere round the
## carrier's feet, so passing does NOT mean a goblin is on screen: a crowd sitting just below a
## sky-facing frame still reads 25/25 (docs/mob-plan.md item 34). The count is published so two
## readings taken from different views are not compared as one, not as a count of visible bodies.
var frustum_pass := 0
var frustum_seen := 0


func _ready() -> void:
	process_priority = GATHER_PRIORITY
	_chunk_manager = get_node_or_null("/root/Main/ChunkManager")
	# What makes the cached list safe: a body that arrives or leaves says so. Both are connected
	# rather than polled, because the alternative is a group walk a frame (below), which is the
	# cost this cache exists to remove.
	var tree := get_tree()
	if tree != null:
		tree.node_added.connect(_on_node_added)
		tree.node_removed.connect(_on_node_removed)


func _on_node_added(node: Node) -> void:
	# `goblin_spawn.gd` (and the probes) put a body in the group BEFORE it enters the tree, so
	# this is the signal that sees a new one.
	if node.is_in_group("goblin"):
		_bodies_valid = false


func _on_node_removed(node: Node) -> void:
	# A group is the Object's and outlives leaving the tree, so a body that died is still in it
	# here. A node removed for any other reason just costs one rebuild.
	if node.is_in_group("goblin"):
		_bodies_valid = false


## Every goblin in the tree, once per change rather than once per frame.
##
## The walk itself is the cheap half: it is `get_nodes_in_group`, which BUILDS a fresh Array of
## every body -- a hundred and ninety of them a frame, and the array is thrown away after a
## second has_method test per body. The list only changes when a goblin arrives or dies, and
## both of those now invalidate it (see _ready).
func _rebuild_bodies() -> void:
	_bodies.clear()
	for node in get_tree().get_nodes_in_group("goblin"):
		var body := node as Node3D
		if body != null and not body.is_queued_for_deletion():
			_bodies.append(body)
	_bodies_valid = true


func _process(delta: float) -> void:
	var started := Time.get_ticks_usec()
	_wait -= delta
	# Throttled, unlike everything else in this file: the push is a material update, not a decision,
	# and a torch that moved 3 cm does not need it sooner than an eighth of a second.
	if _wait <= 0.0:
		_wait = 1.0 / LIGHT_HZ
		_process_lights(delta)
	process_usec += Time.get_ticks_usec() - started
	process_frames += 1


## The gather itself, split out so the row above can time it whole (`mob_lights.process_usec`).
func _process_lights(delta: float) -> void:
	if _chunk_manager == null or not _chunk_manager.has_method(SET_ENTITY_LIGHTS):
		return
	_rescan -= delta
	if not _bodies_valid or _rescan <= 0.0:
		if not _bodies_valid:
			_rebuild_bodies()
		_refresh_carriers()
		_rescan = RESCAN_SECONDS
	# Nothing can emit: nothing to see, so the camera is not even touched. The empty set is pushed
	# once and then left alone, the same rule the comparison below applies to a crowd that had
	# lights and lost them.
	if _carriers.is_empty():
		frustum_pass = 0
		frustum_seen = 0
		if _pushed and _positions.is_empty():
			return
		_positions.clear()
		_ids.clear()
		_remember(_positions, _ids)
		_pushed = true
		_send(_positions, _ids)
		return
	var camera := get_viewport().get_camera_3d()
	if camera == null:
		return
	# Once a frame, not once per test: `is_position_in_frustum` builds the planes from the
	# projection on every call, and the sphere test below is the same question answered cheaper.
	var planes := camera.get_frustum()
	# Nearest first, at most MAX_ENTITY_LIGHTS, held in three parallel arrays that are reused every
	# frame: the list used to be a Dictionary per lit hand plus `sort_custom` over the lot, which is
	# an allocation and a GDScript call per comparison for a handful of torches.
	var positions := _positions
	var ids := _ids
	var away := _away
	positions.clear()
	ids.clear()
	away.clear()
	var cam_at := camera.global_position
	var in_view := 0
	for index in _carriers.size():
		var node := _carriers[index]
		if not is_instance_valid(node):
			# A carrier freed between rescans (a queue_free during a teardown): the crowd list is
			# stale with it, so both are rebuilt on the next frame.
			_bodies_valid = false
			_rescan = 0.0
			break
		# Rejected on the BODY before the hand is asked for, because `call(at_method)` computes a
		# hand's world position and most carriers are off screen or worse than the fourth light.
		# `HAND_REACH` is the bound for "the hand is inside the body's own reach".
		var feet := node.global_position
		if not _light_in_frustum(planes, feet, ENTITY_LIGHT_RADIUS + HAND_REACH):
			continue
		in_view += 1
		if away.size() >= MAX_ENTITY_LIGHTS \
				and feet.distance_to(cam_at) - HAND_REACH >= away[away.size() - 1]:
			continue
		# BOTH hands, and the main one first only because it is the rarer light: one goblin
		# contributing two is legal, and the cap trims the whole list nearest-first. This was a
		# `_gather_hand` call per hand per body -- two hundred script calls a frame at a crowd of a
		# hundred -- so the body of that function is here, run twice per carrier rather than called.
		for hand in 2:
			var at_method: StringName = AT_MAIN if hand == 0 else AT_OFF
			var id: int = _carrier_main[index] if hand == 0 else _carrier_off[index]
			if id <= 0:
				continue
			if not node.has_method(at_method):
				continue
			# The DRAWN item, not the goblin's feet: the arm's swing carries the light with it, and
			# an inspected item's light is in the raised hand rather than at its side.
			var at: Vector3 = node.call(at_method)
			# Whether the light can be SEEN, not how far the camera is from it. The old test was a
			# distance from the camera, and that is what made a torch go out five blocks away: the
			# third-person camera sits four or five blocks behind the player, so a goblin five blocks
			# ahead of him was ten from the camera and dropped -- while its 16-block disc was lighting
			# the ground in the middle of the screen. A light's disc is visible from any distance, so
			# the test is the disc against the frustum.
			if not _light_in_frustum(planes, at, ENTITY_LIGHT_RADIUS):
				continue
			var gap := at.distance_to(cam_at)
			if away.size() >= MAX_ENTITY_LIGHTS and gap >= away[away.size() - 1]:
				continue
			var at_index := away.size()
			while at_index > 0 and away[at_index - 1] > gap:
				at_index -= 1
			away.insert(at_index, gap)
			positions.insert(at_index, at)
			ids.insert(at_index, id)
			if away.size() > MAX_ENTITY_LIGHTS:
				away.resize(MAX_ENTITY_LIGHTS)
				positions.resize(MAX_ENTITY_LIGHTS)
				ids.resize(MAX_ENTITY_LIGHTS)
	frustum_pass = in_view
	frustum_seen = _carriers.size()
	if _pushed and positions == _last_positions and ids == _last_ids:
		return
	_pushed = true
	_remember(positions, ids)
	_send(positions, ids)


## Keep a COPY of what was just pushed, for the next frame's "did anything change?" comparison.
##
## A copy, not `_last_positions = positions`: packed arrays are passed by REFERENCE in GDScript, and
## `positions` is `_positions`, the scratch that is cleared and refilled every frame. Assigned, the
## "last" pushed IS the scratch, so the comparison read an array against itself, was always equal,
## and the lights were pushed once and then never again -- a torch lit the world where its carrier
## stood when the pass first ran, and a carrier that appeared later never lit it at all (3d3db95).
## At most MAX_ENTITY_LIGHTS entries, so the copy is a loop over four and allocates nothing.
func _remember(positions: PackedVector3Array, ids: PackedInt32Array) -> void:
	_last_positions.resize(positions.size())
	_last_ids.resize(ids.size())
	for index in positions.size():
		_last_positions[index] = positions[index]
	for index in ids.size():
		_last_ids[index] = ids[index]


## One push to the world, clocked apart from the gather: it is the half that rebuilds two padded
## arrays and writes eight uniforms, and the row shows it as `push`.
func _send(positions: PackedVector3Array, ids: PackedInt32Array) -> void:
	var started := Time.get_ticks_usec()
	_chunk_manager.call(SET_ENTITY_LIGHTS, positions, ids)
	push_usec += Time.get_ticks_usec() - started


## True when any part of the light's sphere is inside the camera's frustum.
##
## Sphere against the six planes, not seven point tests: outside a plane is `distance_to(centre)
## > radius` (the planes' normals point OUT of the frustum, so an inside point's distance is
## negative). That is slightly more permissive than testing six points on the sphere's axes -- a
## sphere can poke into a corner no axis points at -- and more permissive is the harmless direction
## here: a torch just off the frame can still light what is in it, and nothing is occluded anyway
## (the glow's own known limit, written down in docs/rendering-notes.md).
func _light_in_frustum(planes: Array, at: Vector3, radius: float) -> bool:
	for plane in planes:
		if (plane as Plane).distance_to(at) > radius:
			return false
	return true


## The crowd's carriers, as a rescan finds them: the bodies with an item id in either hand, which
## are the only ones that can put a light in the shaders. This is the expensive read the per-frame
## loop used to do for all hundred bodies, so it runs at `RESCAN_SECONDS` instead.
func _refresh_carriers() -> void:
	_carriers.clear()
	_carrier_main.clear()
	_carrier_off.clear()
	for node in _bodies:
		if not is_instance_valid(node):
			# Freed without a signal we saw: rebuild both lists on the next frame.
			_bodies_valid = false
			return
		var main_id := _hand_id(node, HAND_FIELD_MAIN, GETTER_MAIN)
		var off_id := _hand_id(node, HAND_FIELD_OFF, GETTER_OFF)
		if main_id > 0 or off_id > 0:
			_carriers.append(node)
			_carrier_main.append(main_id)
			_carrier_off.append(off_id)


## One hand's item id, through the body's field or its getter: the field is what `goblin.gd`
## publishes, the getter is what a host without one answers, and 0 is a host with neither.
func _hand_id(node: Node3D, field: StringName, getter: StringName) -> int:
	var value: Variant = node.get(field)
	if value != null:
		return int(value)
	if node.has_method(getter):
		return int(node.call(getter))
	return 0
