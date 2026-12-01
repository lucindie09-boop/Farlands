extends SceneTree
## The native cloud layer end to end, as the script left it:
##
##   - every layer's values, threshold, mask, greedy arrays and texture bytes,
##     hashed against the values recorded from the script before it was deleted;
##   - the real `_ready` -> base-mesh attach time (the work used to be one
##     GDScript thread; it is still one thread, now filling plain vectors);
##   - the frame body: the tile snap and wind offset, the upper layers' local
##     positions, the visibility switch and the day/night tint against a stub
##     ChunkManager.
##
##   probes/probe_cloud_ready.gd
##
## Exits non-zero on a failure.

const SEED := 20261103
const STEP := 7919
const THRESHOLD := 0.58
const COVERAGE := [1.0, 0.5, 0.25]
const EXPECTED_THRESHOLDS := [0.58, 0.658229, 0.697220]
# values, mask, vertices, colours, normals, indices and the RGBA8 texture, all
# recorded from the script with the same calls before its deletion.
const EXPECTED := [
	{"values": 2413463503, "mask": 1239665756, "verts": 3025404319,
		"colors": 24590516, "normals": 2735634452, "indices": 175101349,
		"texture": 3859644173},
	{"values": 1391912128, "mask": 3745936999, "verts": 2004930639,
		"colors": 2191356509, "normals": 3363755887, "indices": 241807519,
		"texture": 1032020664},
	{"values": 2420838977, "mask": 3327264350, "verts": 1362821572,
		"colors": 1125118003, "normals": 550979567, "indices": 2130590934,
		"texture": 291481029},
]

# The same bytes after `ArrayMesh` compresses the colours and normals, plus the
# material each layer is drawn with. Recorded from the script's attached nodes.
const EXPECTED_ATTACHED := [
	{"verts": 3025404319, "colors": 2720201534, "normals": 2927097694,
		"indices": 175101349, "texture": 3859644173, "opacity": 0.82},
	{"verts": 2004930639, "colors": 1820692135, "normals": 3331279889,
		"indices": 241807519, "texture": 1032020664, "opacity": 0.41},
	{"verts": 1362821572, "colors": 1233740903, "normals": 1908929206,
		"indices": 2130590934, "texture": 291481029, "opacity": 0.205},
]

class SunStub:
	extends Node
	var day_night_cycle_enabled := true
	var direction := Vector3(0.0, 1.0, 0.0)

	func get_sun_direction() -> Vector3:
		return direction

var failures := 0

func _check(condition: bool, message: String) -> void:
	if not condition:
		failures += 1
		push_error("PROBE cloud FAIL: " + message)

func _initialize() -> void:
	_run()

func _run() -> void:
	await _identity()
	await _frame_body()
	print("PROBE cloud ready failures=%d" % failures)
	quit(0 if failures == 0 else 1)

func _identity() -> void:
	var layer: Node = ClassDB.instantiate("CloudLayer")
	var base: PackedFloat32Array = layer.call("_cloud_values", SEED)
	var base_count: int = layer.call("_count_above", base, THRESHOLD)
	_check(base.size() == 262144, "base values size %d" % base.size())
	_check(base_count == 80196, "base count %d" % base_count)
	for index in EXPECTED.size():
		var values: PackedFloat32Array = layer.call("_cloud_values", SEED + STEP * index)
		var threshold := THRESHOLD
		if index > 0:
			var target := int(round(float(base_count) * COVERAGE[index]))
			threshold = layer.call("_threshold_for_count", values, target)
		_check(absf(threshold - float(EXPECTED_THRESHOLDS[index])) < 0.000001,
			"layer %d threshold %.6f" % [index, threshold])
		var mask: PackedByteArray = layer.call("_generate_cloud_mask", values, threshold)
		var arrays: Array = layer.call("_build_cloud_arrays", mask)
		var texture: ImageTexture = layer.call("_mask_to_texture", mask)
		var got := {
			"values": hash(values), "mask": hash(mask),
			"verts": hash(arrays[Mesh.ARRAY_VERTEX]),
			"colors": hash(arrays[Mesh.ARRAY_COLOR]),
			"normals": hash(arrays[Mesh.ARRAY_NORMAL]),
			"indices": hash(arrays[Mesh.ARRAY_INDEX]),
			"texture": hash(texture.get_image().get_data()),
		}
		for key in EXPECTED[index]:
			_check(int(got[key]) == int(EXPECTED[index][key]),
				"layer %d %s %d != %d" % [index, key, got[key], EXPECTED[index][key]])
		_check((arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size() > 0,
			"layer %d has no vertices" % index)
		_check((arrays[Mesh.ARRAY_INDEX] as PackedInt32Array).size() % 6 == 0,
			"layer %d indices are not quads" % index)
		print("PROBE cloud layer=%d threshold=%.6f %s" % [index, threshold, str(got)])
	layer.free()

## Every layer's tint, because the base material being right would hide a broken
## upper material.
func _check_tints(nodes: Array, expected: Color, state: String) -> void:
	for index in nodes.size():
		var material := (nodes[index] as MeshInstance3D).material_override as ShaderMaterial
		var tint: Color = material.get_shader_parameter("cloud_color") if material else Color()
		_check(tint.is_equal_approx(expected), "%s tint layer %d %s" % [state, index, tint])

func _frame_body() -> void:
	var viewport := SubViewport.new()
	viewport.size = Vector2i(320, 180)
	root.add_child(viewport)
	var player := Node3D.new()
	player.name = "Player"
	player.position = Vector3(123.0, 64.0, -456.0)
	viewport.add_child(player)
	var sun := SunStub.new()
	sun.name = "ChunkManager"
	viewport.add_child(sun)

	var layer: Node = ClassDB.instantiate("CloudLayer")
	var started := Time.get_ticks_usec()
	viewport.add_child(layer)
	var frames := 0
	for i in 6000:
		await process_frame
		frames += 1
		if (layer as MeshInstance3D).mesh != null:
			break
	var attached := 1 if (layer as MeshInstance3D).mesh != null else 0
	for child in layer.get_children():
		if child is MeshInstance3D and (child as MeshInstance3D).mesh != null:
			attached += 1
	print("PROBE cloud ready attach_ms=%.1f frames=%d attached=%d" % [
		float(Time.get_ticks_usec() - started) / 1000.0, frames, attached])
	_check(attached == 3, "attached %d of 3" % attached)
	var nodes: Array = [layer]
	for child in layer.get_children():
		nodes.append(child)
	for index in nodes.size():
		var node := nodes[index] as MeshInstance3D
		_check(node.mesh != null and node.mesh.get_surface_count() == 1,
			"layer %d has no surface" % index)
		if node.mesh == null or node.mesh.get_surface_count() == 0:
			continue
		var arrays := node.mesh.surface_get_arrays(0)
		var material := node.material_override as ShaderMaterial
		_check(material != null, "layer %d has no material" % index)
		if material == null:
			continue
		var texture := material.get_shader_parameter("cloud_texture") as ImageTexture
		_check(texture != null, "layer %d has no texture" % index)
		var got := {
			"verts": hash(arrays[Mesh.ARRAY_VERTEX]),
			"colors": hash(arrays[Mesh.ARRAY_COLOR]),
			"normals": hash(arrays[Mesh.ARRAY_NORMAL]),
			"indices": hash(arrays[Mesh.ARRAY_INDEX]),
			"texture": hash(texture.get_image().get_data()) if texture != null else 0,
		}
		for key in got:
			_check(int(got[key]) == int(EXPECTED_ATTACHED[index][key]),
				"attached %d %s %d != %d" % [index, key, got[key],
					EXPECTED_ATTACHED[index][key]])
		_check(absf(float(material.get_shader_parameter("cloud_span")) - 3072.0) < 0.001,
			"layer %d span %s" % [index, material.get_shader_parameter("cloud_span")])
		_check(absf(float(material.get_shader_parameter("opacity")) -
			float(EXPECTED_ATTACHED[index]["opacity"])) < 0.0001,
			"layer %d opacity %s" % [index, material.get_shader_parameter("opacity")])
		_check(material.render_priority == 2 + index,
			"layer %d priority %d" % [index, material.render_priority])
		_check(node.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_OFF,
			"layer %d shadow %d" % [index, node.cast_shadow])
	_check(layer.get_child_count() == 2, "upper layer count %d" % layer.get_child_count())
	# Attaching takes a few frames, and `_process` has already been advancing the
	# wind during them; only the height and the snapped z are fixed at this point.
	var before: Vector3 = layer.get_global_position()
	_check(is_equal_approx(before.y, 408.0) and is_equal_approx(before.z, 0.0),
		"initial position %s" % before)
	_check(layer.day_color.is_equal_approx(Color(1.0, 1.0, 1.0, 1.0)),
		"day colour %s" % layer.day_color)
	_check(layer.night_color.is_equal_approx(Color(0.0, 0.0, 0.0, 1.0)),
		"night colour %s" % layer.night_color)
	_check(layer.cloud_layers == 3, "layers %d" % layer.cloud_layers)
	_check(is_equal_approx(layer.cloud_layer_spacing, 256.0),
		"spacing %f" % layer.cloud_layer_spacing)

	# 0.5 s at 1.2 blocks/s: the wind offset and the snapped tile move together.
	layer.call("step", 0.5)
	var after: Vector3 = layer.get_global_position()
	_check(after.is_equal_approx(Vector3(before.x + 0.6, 408.0, 0.0)),
		"stepped position %s from %s" % [after, before])
	var upper_a := layer.get_child(0) as MeshInstance3D
	var upper_b := layer.get_child(1) as MeshInstance3D
	_check(upper_a.position.is_equal_approx(Vector3(0.0, 256.0, 0.0)),
		"upper 1 position %s" % upper_a.position)
	_check(upper_b.position.is_equal_approx(Vector3(0.0, 512.0, 0.0)),
		"upper 2 position %s" % upper_b.position)
	_check(upper_a.visible and upper_b.visible, "upper layers hidden")

	var material := layer.get_material_override() as ShaderMaterial
	_check(material != null and material.get_shader_parameter("cloud_texture") != null,
		"base material has no texture")
	var color := material.get_shader_parameter("cloud_color") as Color
	_check(color.is_equal_approx(Color(1.0, 1.0, 1.0, 1.0)), "day tint %s" % color)
	_check_tints(nodes, Color(1.0, 1.0, 1.0, 1.0), "day")

	# A horizon sun is half way between the night and day elevations; a disabled
	# cycle reports day even with that sun.
	sun.direction = Vector3(1.0, 0.0, 0.0)
	layer.call("step", 0.0)
	color = material.get_shader_parameter("cloud_color") as Color
	_check(color.is_equal_approx(Color(0.5, 0.5, 0.5, 1.0)), "horizon tint %s" % color)
	_check_tints(nodes, Color(0.5, 0.5, 0.5, 1.0), "horizon")
	sun.day_night_cycle_enabled = false
	layer.call("step", 0.0)
	color = material.get_shader_parameter("cloud_color") as Color
	_check(color.is_equal_approx(Color(1.0, 1.0, 1.0, 1.0)), "disabled tint %s" % color)
	_check_tints(nodes, Color(1.0, 1.0, 1.0, 1.0), "disabled")

	layer.set_cloud_layers(2)
	_check(layer.get_cloud_layers() == 2, "set_cloud_layers %d" % layer.get_cloud_layers())
	_check(upper_b.visible == false, "third layer still visible")
	layer.set_cloud_layer_spacing(128.0)
	_check(is_equal_approx(layer.get_cloud_layer_spacing(), 128.0),
		"set spacing %f" % layer.get_cloud_layer_spacing())
	_check(upper_a.position.is_equal_approx(Vector3(0.0, 128.0, 0.0)),
		"resized upper position %s" % upper_a.position)
	layer.set_cloud_layers(3)
	layer.set_cloud_layer_spacing(256.0)
	_check(upper_b.visible, "third layer did not return")
	layer.set_cloud_layers(0)
	for index in nodes.size():
		_check(not (nodes[index] as MeshInstance3D).visible, "layer %d visible at 0" % index)
	layer.set_cloud_layers(3)
	for index in nodes.size():
		_check((nodes[index] as MeshInstance3D).visible, "layer %d hidden at 3" % index)

	viewport.queue_free()
	await process_frame
