extends SceneTree
## Does the seam build the same surface the engine path builds?
##
## The claim "byte-identical" from the backend commit needs checking on the Godot
## side, before any call site moves: this builds one chunk surface through
## mesh_add_surface_from_arrays (what mesh_manager_upload does today) and the same
## bytes through GodotRenderDevice, then compares the surface count and every
## array the engine reports back.
##
##   <godot> --path . --script res://probes/probe_seam_compare.gd
##
## Exit 0 only when the surfaces match and the device freed its handle.

func _initialize() -> void:
	var probe: Object = ClassDB.instantiate("RenderSeamProbe")
	if probe == null:
		print("PROBE FAIL: RenderSeamProbe is not registered")
		quit(1)
		return
	var r: Object = probe.call("compare_chunk_surface")
	print("PROBE seam_compare ", r)
	var ok: bool = r.get("ok") == true
	print("PROBE %s" % ("OK" if ok else "FAILED"))
	quit(0 if ok else 1)
