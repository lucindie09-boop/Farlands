extends SceneTree
## The worldgen-through-the-real-tables baseline for the config-loader refactor.
##
## `data/biomes.json` and `data/vegetation.json` are read at engine boot by
## BiomeConfig and VegetationConfig, and nothing else in the build reads them, so
## this probe is the only executable evidence of what those two loaders produced.
## It pins the seed, lets the engine stream a fixed neighbourhood, and hashes the
## block ids that the loaded tables decide:
##
##   ground height     <- per-biome height amplification (biomes.json)
##   surface block     <- per-biome surface / subsurface materials
##   canopy counts     <- tree_density, tree_variants, hills.chunk_chance_pct,
##                        tree_trunk_height (biomes.json + vegetation.json)
##
## The digest is over block ids only, so it is stable across a mesh, shader or UI
## change and moves only when a worldgen input moves.
##
## Run: probes/run_probe.sh probes/probe_worldgen_config_digest.gd
## (or: Godot --headless --path . --script res://probes/probe_worldgen_config_digest.gd)
##
## Record the four printed lines BEFORE the loader change and diff them after.
## Component counts sit beside the digest on purpose: a mismatch then says which
## input moved instead of only that something did.

const WORLD_SEED := 0x5EED1234
const RENDER_DISTANCE := 4
const ORIGIN_Y := 512          # the macro surface base
const SCAN_TOP := ORIGIN_Y + 24
const SCAN_BOTTOM := ORIGIN_Y - 24
const TRANSECT := 25           # 25 x 25 columns, 5 blocks apart = 120 blocks
const TRANSECT_STEP := 5

var _cm: Node = null


func _initialize() -> void:
	_run()


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE error: Main.tscn did not load")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	await process_frame
	_cm = main.get_node_or_null("ChunkManager")
	if _cm == null:
		print("PROBE error: no ChunkManager under Main")
		quit(1)
		return
	_cm.set("seed", WORLD_SEED)
	_cm.set("render_distance", RENDER_DISTANCE)
	# A digest over ungenerated chunks would be a stable hash of air, which is
	# worse than no baseline: refuse rather than print one.
	if not await _wait_for_ground(0, 0):
		print("PROBE error: the chunk at the origin never generated")
		quit(1)
		return
	await _frames(120)

	var hash := 1469598103934665603
	var ground_min := 1 << 30
	var ground_max := -(1 << 30)
	var surfaces := {}
	var canopy := {"logs": 0, "leaves": 0, "water": 0, "other": 0}
	var name_of := {}

	# A transect crosses several climate columns, which is what makes the ground
	# heights a biome-amplification signature rather than one column's value.
	for gz in TRANSECT:
		for gx in TRANSECT:
			var x: int = gx * TRANSECT_STEP
			var z: int = gz * TRANSECT_STEP
			var y := _ground(x, z)
			if y == 0:
				continue
			ground_min = mini(ground_min, y)
			ground_max = maxi(ground_max, y)
			hash = _mix(hash, x)
			hash = _mix(hash, z)
			hash = _mix(hash, y)
			var surface := int(_cm.get_block(x, y, z))
			var below := int(_cm.get_block(x, y - 1, z))
			hash = _mix(hash, surface)
			hash = _mix(hash, below)
			surfaces[surface] = int(surfaces.get(surface, 0)) + 1

	# One chunk at full resolution, because canopy blocks are sparse enough that
	# a transect walks past them: this is where a tree either exists or does not.
	for y in range(SCAN_BOTTOM, SCAN_TOP):
		for z in 32:
			for x in 32:
				var id := int(_cm.get_block(x, y, z))
				hash = _mix(hash, id)
				if id == 0:
					continue
				if not name_of.has(id):
					name_of[id] = str(_cm.get_block_name(id))
				var n: String = name_of[id]
				if n.contains("log"):
					canopy["logs"] += 1
				elif n.contains("leaves"):
					canopy["leaves"] += 1
				elif n.contains("water"):
					canopy["water"] += 1
				elif y > SCAN_BOTTOM + 4:
					canopy["other"] += 1

	print("PROBE worldgen_config_digest = %d" % hash)
	print("PROBE ground y range = %d..%d over a %dx%d transect" % [
		ground_min, ground_max, TRANSECT, TRANSECT])
	print("PROBE surfaces = %s" % str(surfaces))
	print("PROBE canopy = %s" % str(canopy))
	print("PROBE settings: seed=%d render_distance=%d" % [WORLD_SEED, RENDER_DISTANCE])
	quit(0)


## FNV-1a, kept inside int64 so the printed digest is always a positive number:
## a 0xFFFFFFFFFFFFFFFF literal is a parse hazard in GDScript's signed ints.
func _mix(hash: int, value: int) -> int:
	return ((hash ^ value) * 1099511628211) & 0x7FFFFFFFFFFFFFFF


## The highest non-air block in a column, or 0. Scans down from above the band
## the generator can reach so a tall canopy cannot hide the ground.
func _ground(x: int, z: int) -> int:
	for y in range(SCAN_TOP + 40, 1, -1):
		if int(_cm.get_block(x, y, z)) != 0:
			return y
	return 0


func _wait_for_ground(x: int, z: int) -> bool:
	for _i in 1200:
		if _ground(x, z) != 0:
			return true
		await process_frame
	return false


func _frames(count: int) -> void:
	for _i in count:
		await process_frame
