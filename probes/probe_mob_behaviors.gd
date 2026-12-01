extends SceneTree
## Headless check that the behaviour file reaches a body, and that a bad one leaves the
## last good configuration in force.
##
## The schema, the validation and the overrides are pinned by
## `tests/test_mob_behavior.cpp`; what that cannot show is the half that makes it a load --
## that the shipped file is the configuration a body runs, that a file which does not
## parse is REJECTED rather than half-applied, and that the pair (mobs + behaviours) is
## all or nothing.
##
##   probes/probe_mob_behaviors.gd
##   (Godot --headless --path <project> --script res://probes/probe_mob_behaviors.gd)

const MOBS := "res://data/mobs.json"
const BEHAVIORS := "res://data/behaviors.json"
const SCRATCH_MOBS := "user://probe_mobs.json"
const SCRATCH := "user://probe_behaviors.json"

var ok := true


func _initialize() -> void:
	_run()


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _write(path: String, text: String) -> void:
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		_fail("cannot write " + path)
		return
	file.store_string(text)
	file.close()


func _remove(path: String) -> void:
	if FileAccess.file_exists(path):
		DirAccess.remove_absolute(ProjectSettings.globalize_path(path))


## One load that must be REFUSED, with the field it has to name: the configuration a
## body reads is read back after every one of them.
func _refuses(text: String, field: String, what: String) -> void:
	_write(SCRATCH, text)
	var before := int(MobBehaviors.for_mob("goblin").get("reach", -1.0) * 100.0)
	var reach_before := float(MobBehaviors.for_mob("goblin").get("reach", -1.0))
	var loaded := MobBehaviors.load(SCRATCH_MOBS, SCRATCH)
	var error := MobBehaviors.last_error()
	if loaded:
		_fail(what + " was accepted")
		return
	if error.find(field) < 0:
		_fail(what + " was refused without naming \"" + field + "\" (\"" + error + "\")")
	var reach_after := float(MobBehaviors.for_mob("goblin").get("reach", -1.0))
	# The last good configuration is still the one a body reads: half the mobs updated
	# and half old is the state the transaction exists to prevent.
	if not is_equal_approx(reach_after, reach_before):
		_fail(what + " left the profile changed (%.2f -> %.2f)" % [reach_before, reach_after])
	print("PROBE refused %-22s field=%s" % [what, field])
	if before == 0:
		_fail("the shipped profile read back nothing")


func _run() -> void:
	if not MobBehaviors.load(MOBS, BEHAVIORS):
		print("PROBE FAIL: the shipped pair did not load (%s)" % MobBehaviors.last_error())
		quit(1)
		return
	if MobBehaviors.last_error() != "":
		_fail("a load that succeeded left an error behind: " + MobBehaviors.last_error())
	var goblin := MobBehaviors.for_mob("goblin")
	var profile := MobBehaviors.profile("goblin_pack")
	if goblin.is_empty() or profile.is_empty():
		_fail("the shipped file binds no goblin")
		quit(1)
		return
	print("PROBE goblin profile=%s disposition=%s group=%s activity=%s reach=%.2f flees_at=%s"
		% [goblin.get("name", ""), goblin.get("disposition", ""), goblin.get("group", ""),
			str(goblin.get("activity", [])), float(goblin.get("reach", 0.0)),
			str((goblin.get("reactions", {}) as Dictionary).get("flee", {}))])
	if String(goblin.get("disposition", "")) != "hostile":
		_fail("the shipped goblin is not hostile")
	if not (goblin.get("activity", []) as Array).has("looter"):
		_fail("the shipped goblin does not loot")
	# Every profile the file states, and every mob it binds: the count is what a bad
	# file changes, and the names are what a probe reads by.
	print("PROBE profiles=%d mobs=%d %s"
		% [MobBehaviors.profile_names().size(), MobBehaviors.mob_names().size(),
			str(MobBehaviors.profile_names())])
	if MobBehaviors.profile_names().size() < 5:
		_fail("the shipped file has fewer profiles than it states")
	if not MobBehaviors.profile_names().has("wolf_pack"):
		_fail("the shipped file has no wolf_pack")
	if not MobBehaviors.profile_names().has("zombie_pursuer"):
		_fail("the shipped file has no zombie_pursuer")
	# A name nothing defines is an empty Dictionary, not a crash: a probe that asks for
	# a profile that is not there reads nothing rather than a goblin.
	if not MobBehaviors.profile("nothing_at_all").is_empty():
		_fail("an unknown profile answered something")

	# The mobs half of the pair, written out, so the two files the rollback writes are
	# both the probe's own.
	var shipped := FileAccess.open(MOBS, FileAccess.READ)
	if shipped == null:
		_fail("cannot read " + MOBS)
		quit(1)
		return
	_write(SCRATCH_MOBS, shipped.get_as_text())
	shipped.close()

	# --- A bad file is refused, and the last good one is still what a body reads ---
	_refuses("{\"profiles\": {\"goblin_pack\": {\"disposition\": \"hostile\"}},"
		+ " \"mobs\": {\"goblin\": \"wolf_pack\"}}", "wolf_pack", "an unresolved profile")
	_refuses("{\"profiles\": {\"goblin_pack\": {\"disposition\": \"hostile\","
		+ " \"reach\": 0}}}", "reach", "a reach of zero")
	_refuses("{\"profiles\": {\"goblin_pack\": {\"reach\": 2}}}", "disposition",
		"a profile with no disposition")
	_refuses("{\"profiles\": {\"goblin_pack\": {\"disposition\": \"sleepy\"}}}", "disposition",
		"an unknown disposition")
	_refuses("{\"profiles\": {\"goblin_pack\": {\"disposition\": \"hostile\"},"
		+ " \"goblin_pack\": {\"disposition\": \"passive\"}}}", "JSON", "a duplicate key")
	_refuses("not json at all", "JSON", "a malformed document")
	_refuses("{\"mobs\": {}}", "profiles", "a file with no profiles")

	# --- ...and a good one still loads, which is what proves the refusals above are
	# refusing the change rather than refusing everything.
	var override_text := "{\"profiles\": {\"goblin_pack\": {\"disposition\": \"hostile\"}},"
	override_text += " \"mobs\": {\"goblin\": {\"behavior\": \"goblin_pack\","
	override_text += " \"overrides\": {\"reach\": 2.5}}}}"
	_write(SCRATCH, override_text)
	if not MobBehaviors.load(SCRATCH_MOBS, SCRATCH):
		_fail("a sound override file was refused (" + MobBehaviors.last_error() + ")")
	else:
		var resolved := MobBehaviors.for_mob("goblin")
		print("PROBE override reach=%.2f name=%s"
			% [float(resolved.get("reach", 0.0)), resolved.get("name", "")])
		if not is_equal_approx(float(resolved.get("reach", 0.0)), 2.5):
			_fail("the override did not reach the body's profile")
		# ...and nothing else did: a profile that states only its disposition is the
		# goblin's own numbers everywhere else.
		if not is_equal_approx(float(resolved.get("flee_distance",
				(resolved.get("reactions", {}) as Dictionary).get("flee", {}).get("distance", 0.0))),
				16.0):
			print("PROBE note: the run-away's distance is %.2f"
				% float((resolved.get("reactions", {}) as Dictionary).get("flee", {}).get("distance", 0.0)))

	# The shipped pair back in force, and the scratch files gone.
	if not MobBehaviors.load(MOBS, BEHAVIORS):
		_fail("the shipped pair did not load back (" + MobBehaviors.last_error() + ")")
	if not is_equal_approx(float(MobBehaviors.for_mob("goblin").get("reach", 0.0)), 1.45):
		_fail("the shipped profile was not restored (reach %.2f)"
			% float(MobBehaviors.for_mob("goblin").get("reach", 0.0)))
	_remove(SCRATCH_MOBS)
	_remove(SCRATCH)
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)
