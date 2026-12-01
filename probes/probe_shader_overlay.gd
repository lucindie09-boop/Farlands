extends SceneTree
## The shader-effect stack as nodes and values, without a world.
##
## `probe_shaders_shot.gd` is the rendered check (windowed, the real menu and the
## live world). This one is its headless skeleton: the registry's order and names,
## every pass's own rect and back-buffer copy, the two history viewports and their
## swap, a value reaching the material it names, a material effect's switch, the
## camera effect's additive write and its undo, and `frame_size`. It builds the
## overlay alone over a flat colour, in a SubViewport of its own, so nothing here
## reads or writes the player's settings.
##
## The overlay is the native class, instantiated from ClassDB; its frame body is
## called through `step` (a native virtual is not callable by name).
##
##   "$GODOT" --headless --path . --script res://probes/probe_shader_overlay.gd

const DEFINITIONS := "res://data/shaders.json"

## A stand-in engine: the two vertex methods are all `find_world` asks for, and the
## counters are what makes a walk visible. A pass toggle must not reach it; a
## material effect must.
class StubWorld:
	extends Node

	var bend_calls := 0
	var horizon_calls := 0

	func set_world_bend(_enabled: bool, _amount: float, _radius: float, _rise: float) -> void:
		bend_calls += 1

	func set_world_horizon(_enabled: bool, _radius: float) -> void:
		horizon_calls += 1
const PASS_Z := 0
const WORLD_Z := -1

var _failures := 0
var _overlay: Control = null
var _camera: Camera3D = null
var _definitions: Array = []
var _ids: Array = []
var _kinds: Array = []
var _frame := Vector2.ZERO


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-64s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _find_child(parent: Node, name: String) -> Node:
	return parent.get_node_or_null(NodePath(name)) if parent != null else null


func _definition(id: String) -> Dictionary:
	for definition in _definitions:
		if String(definition.get("id", "")) == id:
			return definition
	return {}


func _param(id: String, key: String) -> Dictionary:
	for param in _definition(id).get("params", []):
		if String(param.get("key", "")) == key:
			return param
	return {}


func _step(delta: float) -> void:
	if _overlay.has_method("step"):
		_overlay.call("step", delta)
	else:
		_overlay.call("_process", delta)


func _run() -> void:
	# The registry, read independently of the node: what the checks below expect.
	var file := FileAccess.open(DEFINITIONS, FileAccess.READ)
	if file == null:
		print("PROBE FAIL: no %s" % DEFINITIONS)
		_finish(1)
		return
	var parsed = JSON.parse_string(file.get_as_text())
	file.close()
	_definitions = parsed.get("shaders", []) if parsed is Dictionary else []
	_kinds = parsed.get("kinds", []) if parsed is Dictionary else []
	for definition in _definitions:
		_ids.append(String(definition.get("id", "")))

	# A flat frame under the overlay, in a viewport of its own, and a camera for the
	# one effect that moves it.
	var viewport := SubViewport.new()
	viewport.size = Vector2i(640, 480)
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	var host := Control.new()
	host.size = Vector2.ONE * 640.0
	viewport.add_child(host)
	var background := ColorRect.new()
	background.set_anchors_preset(Control.PRESET_FULL_RECT)
	background.color = Color(0.2, 0.4, 0.6)
	background.mouse_filter = Control.MOUSE_FILTER_IGNORE
	host.add_child(background)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 0, 2)
	viewport.add_child(_camera)
	_camera.current = true

	if not ClassDB.class_exists("ShaderOverlay"):
		print("PROBE FAIL: no ShaderOverlay class")
		_finish(1)
		return
	_overlay = ClassDB.instantiate("ShaderOverlay") as Control
	if _overlay == null:
		print("PROBE FAIL: could not instantiate the overlay")
		_finish(1)
		return
	host.add_child(_overlay)
	for i in 4:
		await process_frame
	_frame = viewport.get_visible_rect().size

	# The engine half of a vertex effect: a pass toggle must leave the world alone,
	# and a material effect must reach it. The stub is a sibling of the overlay, which
	# is where `_find_world` looks after the overlay itself.
	var engine_stub := StubWorld.new()
	host.add_child(engine_stub)
	await process_frame
	engine_stub.bend_calls = 0
	engine_stub.horizon_calls = 0
	_overlay.call("set_enabled", "crt", true)
	for i in 2:
		await process_frame
	var pass_walked: int = engine_stub.bend_calls + engine_stub.horizon_calls
	_overlay.call("set_enabled", "crt", false)
	_overlay.call("set_enabled", "bend", true)
	for i in 2:
		await process_frame
	var bend_walked: int = engine_stub.bend_calls
	_overlay.call("set_enabled", "bend", false)
	await process_frame
	_ok("vertex: a pass toggle leaves the world alone, a material effect reaches it",
		pass_walked == 0 and bend_walked > 0,
		"pass %d call(s), bend %d call(s)" % [pass_walked, bend_walked])

	_ok("registry: the class is native", true)
	_ok("registry: the ids, in file order",
		_overlay.call("get_shader_ids") == _ids,
		str(_overlay.call("get_shader_ids")))
	_ok("registry: the kinds, in file order",
		_overlay.call("get_kinds") == _kinds,
		str(_overlay.call("get_kinds")))
	var names_ok := true
	for definition in _definitions:
		var id := String(definition.get("id", ""))
		if String(_overlay.call("get_shader_name", id)) != String(definition.get("name", id)):
			names_ok = false
	_ok("registry: every id answers its own name", names_ok)

	# A pass gets a rect and its own copy; a material effect gets neither.
	var passes: Array = []
	for definition in _definitions:
		var kind := String(definition.get("kind", "screen"))
		if kind != "vertex" and kind != "texture" and kind != "camera":
			passes.append(definition)
	var rects: Array = []
	for child in _overlay.get_children():
		if child is ColorRect:
			rects.append(child)
	_ok("passes: one rect per pass effect and no other",
		rects.size() == passes.size() and passes.size() > 0,
		"%d rect(s) for %d pass(es)" % [rects.size(), passes.size()])
	var layers_ok := true
	var copies_ok := true
	var shaders_ok := true
	var frame_ok := true
	var history_ok := true
	for i in rects.size():
		var definition: Dictionary = passes[i]
		var id := String(definition.get("id", ""))
		var rect := rects[i] as ColorRect
		var copy := _find_child(_overlay, id + "BackBuffer") as BackBufferCopy
		var material := rect.material as ShaderMaterial
		var world := String(definition.get("kind", "screen")) == "world"
		if rect.name != id or copy == null or rect.z_index != (WORLD_Z if world else PASS_Z) \
				or not is_equal_approx(rect.anchor_right, 1.0) \
				or not is_equal_approx(rect.anchor_bottom, 1.0) \
				or rect.mouse_filter != Control.MOUSE_FILTER_IGNORE:
			layers_ok = false
		if copy == null or copy.z_index != (WORLD_Z if world else PASS_Z) \
				or copy.copy_mode != BackBufferCopy.COPY_MODE_DISABLED \
				or copy.visible:
			copies_ok = false
		if material == null or material.shader == null \
				or material.shader.resource_path != String(definition.get("shader", "")):
			shaders_ok = false
		elif material.shader.get_shader_uniform_list().any(
				func(u): return String(u["name"]) == "frame_size"):
			if material.get_shader_parameter("frame_size") != _frame:
				frame_ok = false
		if material != null and material.shader != null:
			var wants_history := material.shader.get_shader_uniform_list().any(
				func(u): return String(u["name"]) == "previous_frame")
			var a = _find_child(_overlay, id + "HistoryA")
			var b = _find_child(_overlay, id + "HistoryB")
			if wants_history:
				var frame_a = _find_child(a, "Frame")
				var frame_b = _find_child(b, "Frame")
				if a == null or b == null or frame_a == null or frame_b == null \
						or a.render_target_update_mode != SubViewport.UPDATE_DISABLED \
						or b.render_target_update_mode != SubViewport.UPDATE_DISABLED \
						or frame_a.texture == null or frame_b.texture == null:
					history_ok = false
			elif a != null or b != null:
				history_ok = false
	_ok("passes: name, full rect, pointer and z_index by kind", layers_ok)
	_ok("passes: an off copy exists, hidden and disabled", copies_ok)
	_ok("passes: each draws its registry shader", shaders_ok)
	_ok("passes: frame_size is the viewport's size", frame_ok)
	_ok("history: the pairs exist disabled and hold a frame", history_ok)

	# Turning a pass on: the rect and its copy, and back off.
	var crt := _find_child(_overlay, "crt") as ColorRect
	var crt_copy := _find_child(_overlay, "crtBackBuffer") as BackBufferCopy
	_overlay.call("set_enabled", "crt", true)
	var on = _overlay.call("is_enabled", "crt") and crt.visible \
		and crt_copy.visible and crt_copy.copy_mode == BackBufferCopy.COPY_MODE_VIEWPORT
	_overlay.call("set_enabled", "crt", false)
	var off = not _overlay.call("is_enabled", "crt") and not crt.visible \
		and not crt_copy.visible and crt_copy.copy_mode == BackBufferCopy.COPY_MODE_DISABLED
	_ok("enable: a pass shows its rect and copy, and hides both again", on and off,
		"on %s, off %s" % [on, off])

	# A value reaches the material the registry names, and reads back.
	var param := _param("crt", "curvature")
	if not param.is_empty():
		var before = _overlay.call("get_value", "crt", "curvature")
		_overlay.call("set_value", "crt", "curvature", 0.25)
		var material := crt.material as ShaderMaterial
		var pushed = float(material.get_shader_parameter("curvature")) == 0.25 \
			and float(_overlay.call("get_value", "crt", "curvature")) == 0.25
		_overlay.call("set_value", "crt", "curvature", before)
		_ok("value: set_value reaches the shader and get_value", pushed,
			"before %s" % str(before))
	else:
		_ok("value: the crt has a curvature param", false)

	# A material effect's switch is a uniform on the world's own materials.
	var bend := _definition("bend")
	var bend_materials: Array = []
	for path in bend.get("materials", []):
		var loaded := load(String(path)) as ShaderMaterial
		if loaded != null:
			bend_materials.append(loaded)
	_overlay.call("set_enabled", "bend", true)
	var bend_on := true
	for m in bend_materials:
		if not is_equal_approx(float(m.get_shader_parameter("world_bend_on")), 1.0):
			bend_on = false
	_overlay.call("set_enabled", "bend", false)
	var bend_off := true
	for m in bend_materials:
		if not is_equal_approx(float(m.get_shader_parameter("world_bend_on")), 0.0):
			bend_off = false
	_ok("material: the switch reaches every material and comes back",
		bend_materials.size() == 2 and bend_on and bend_off,
		"%d material(s), on %s, off %s" % [bend_materials.size(), bend_on, bend_off])

	# The camera effect adds to the camera and takes exactly its own write back.
	var base := Vector2(_camera.h_offset, _camera.v_offset)
	_overlay.call("set_enabled", "camera_jitter", true)
	_overlay.call("set_value", "camera_jitter", "camera_jitter_strength", 0.1)
	_overlay.call("set_value", "camera_jitter", "camera_jitter_rate", 1000.0)
	_step(1.0 / 60.0)
	_step(1.0 / 60.0)
	var moved := Vector2(_camera.h_offset, _camera.v_offset) - base
	_overlay.call("set_enabled", "camera_jitter", false)
	_step(1.0 / 60.0)
	var back := Vector2(_camera.h_offset, _camera.v_offset) - base
	_ok("camera: the effect moves the eye and the off switch puts it back",
		moved.length() > 0.0 and back.length() < 1e-6,
		"moved %s, back %s" % [moved, back])

	# The history pair swaps one frame behind the pass, and stops with its effect.
	_overlay.call("set_enabled", "phosphor", true)
	_step(1.0 / 60.0)
	var a := _find_child(_overlay, "phosphorHistoryA") as SubViewport
	var b := _find_child(_overlay, "phosphorHistoryB") as SubViewport
	var phosphor := _find_child(_overlay, "phosphor") as ColorRect
	var material := phosphor.material as ShaderMaterial
	var priming = a.render_target_update_mode == SubViewport.UPDATE_ALWAYS \
		and b.render_target_update_mode == SubViewport.UPDATE_ALWAYS
	_step(1.0 / 60.0)
	var one_on = (a.render_target_update_mode == SubViewport.UPDATE_ALWAYS) \
		!= (b.render_target_update_mode == SubViewport.UPDATE_ALWAYS)
	var held: Texture2D = b.get_texture() if a.render_target_update_mode == SubViewport.UPDATE_ALWAYS \
		else a.get_texture()
	var behind = material.get_shader_parameter("previous_frame") == held
	_overlay.call("set_enabled", "phosphor", false)
	_step(1.0 / 60.0)
	var stopped = a.render_target_update_mode == SubViewport.UPDATE_DISABLED \
		and b.render_target_update_mode == SubViewport.UPDATE_DISABLED
	_ok("history: priming lights both, then the pair swaps one frame behind",
		priming and one_on and behind, "priming %s, one %s, behind %s"
			% [priming, one_on, behind])
	_ok("history: switching off stops both", stopped)

	# A resize is a signal, not a per-frame walk: the overlay's own size, every
	# pass's frame_size and both history viewports (and the Frame inside them)
	# follow the visible rect.
	var port := _overlay.get_viewport() as SubViewport
	port.size = Vector2i(800, 600)
	for i in 2:
		await process_frame
	var grown := Vector2(800, 600)
	var crt_now := _find_child(_overlay, "crt") as ColorRect
	var crt_material := crt_now.material as ShaderMaterial
	var a_now := _find_child(_overlay, "phosphorHistoryA") as SubViewport
	var b_now := _find_child(_overlay, "phosphorHistoryB") as SubViewport
	var frame_now := a_now.get_node_or_null("Frame") as TextureRect
	var frame_grown: bool = _overlay.size == grown and crt_material.get_shader_parameter("frame_size") == grown
	var history_grown: bool = a_now.size == Vector2i(800, 600) and b_now.size == Vector2i(800, 600) and frame_now.size == grown
	_ok("frame_size: a resize reaches the passes and both history viewports",
		frame_grown and history_grown, "overlay %s, pass %s, history %s"
			% [_overlay.size, crt_material.get_shader_parameter("frame_size"),
				history_grown])

	# Nothing is left on.
	var left: Array = []
	for id in _ids:
		if bool(_overlay.call("is_enabled", id)):
			left.append(id)
	_ok("state: every effect is off again", left.is_empty(), str(left))
	_finish(0)


func _finish(code: int) -> void:
	print("PROBE shader overlay: %d failure(s)" % _failures)
	quit(1 if _failures else code)
