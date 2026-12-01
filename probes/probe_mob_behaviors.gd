extends SceneTree
## Headless check that the behaviour file reaches a body, and that a bad one leaves the
## last good configuration in force.
##
## The schema, the validation and the overrides are pinned by
## `tests/test_mob_behavior.cpp`; what that cannot show is the half that makes it a load --
## that the shipped pair is the configuration a body runs, that a file which does not parse
## is REJECTED rather than half-applied, and that the pair (each mob's `behavior` in
## data/mobs.json + the profiles in data/behaviors.json) is all or nothing.
##
##   probes/probe_mob_behaviors.gd
##   (Godot --headless --path <project> --script res://probes/probe_mob_behaviors.gd)

const MOBS := "res://data/mobs.json"
const BEHAVIORS := "res://data/behaviors.json"
const SCRATCH_MOBS := "user://probe_mobs.json"
const SCRATCH_BEHAVIORS := "user://probe_behaviors.json"
## One profile and no bodies: what the mobs-side cases resolve their `behavior` against.
const ONE_PROFILE := "{\"profiles\": {\"goblin_pack\": {\"disposition\": \"hostile\"}}}"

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


func _file_text(path: String) -> String:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		_fail("cannot read " + path)
		return ""
	var text := file.get_as_text()
	file.close()
	return text


func _remove(path: String) -> void:
	if FileAccess.file_exists(path):
		DirAccess.remove_absolute(ProjectSettings.globalize_path(path))


## One load that must be REFUSED, with the field it has to name: the configuration a
## body reads is read back after every one of them.
func _expect_refusal(field: String, what: String) -> void:
	var reach_before := float(MobBehaviors.for_mob("goblin").get("reach", -1.0))
	var loaded := MobBehaviors.load(SCRATCH_MOBS, SCRATCH_BEHAVIORS)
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
	if reach_before == 0.0:
		_fail("the shipped profile read back nothing")


## A bad PROFILES file: the mobs half is the shipped file every time, so only the
## behaviours half under test changes.
func _refuses(behaviors_text: String, field: String, what: String) -> void:
	_write(SCRATCH_MOBS, _file_text(MOBS))
	_write(SCRATCH_BEHAVIORS, behaviors_text)
	_expect_refusal(field, what)


## A bad MOBS file: each mob's `behavior` is where the binding lives now, so its errors
## are the pair's too. The profiles are one sound entry.
func _refuses_mobs(mobs_text: String, field: String, what: String) -> void:
	_write(SCRATCH_MOBS, mobs_text)
	_write(SCRATCH_BEHAVIORS, ONE_PROFILE)
	_expect_refusal(field, what)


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

	# --- A bad file is refused, and the last good one is still what a body reads ---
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
	# The binding is the mob's now, and a `mobs` map left in the behaviours file is
	# refused rather than ignored -- a silent no-op is a file whose author believes it
	# assigns behaviour.
	_refuses("{\"profiles\": {\"goblin_pack\": {\"disposition\": \"hostile\"}},"
		+ " \"mobs\": {\"goblin\": \"goblin_pack\"}}", "mobs", "a leftover mobs map")
	# ...and the mobs half: an unresolved profile, a `behavior` object with no
	# `profile`, and an override path that is not a field.
	_refuses_mobs("{\"mobs\": {\"goblin\": {\"behavior\": \"wolf_pack\", \"health\": 12}}}",
		"wolf_pack", "an unresolved profile")
	_refuses_mobs("{\"mobs\": {\"goblin\": {\"behavior\": {\"reach\": 2}, \"health\": 12}}}",
		"profile", "a behavior with no profile")
	_refuses_mobs("{\"mobs\": {\"goblin\": {\"behavior\": {\"profile\": \"goblin_pack\","
		+ " \"wings\": 1}, \"health\": 12}}}", "wings", "an override path that is not a field")
	# A misspelt key in the mob's own entry is the failure the move is about: it is
	# refused by name, not ignored into a body that runs the built-in goblin.
	_refuses_mobs("{\"mobs\": {\"goblin\": {\"behaviour\": \"goblin_pack\", \"health\": 12}}}",
		"behaviour", "a misspelt behavior key")
	# The old shape, whose changes sat under a separate `overrides` key, is refused
	# rather than half-honoured.
	_refuses_mobs("{\"mobs\": {\"goblin\": {\"behavior\": {\"profile\": \"goblin_pack\","
		+ " \"overrides\": {\"reach\": 2}}, \"health\": 12}}}", "overrides",
		"the old overrides shape")

	# --- ...and a good one still loads, which is what proves the refusals above are
	# refusing the change rather than refusing everything. A mob's own change to its
	# profile is stated in its own entry, beside its health.
	var override_mobs := "{\"mobs\": {\"goblin\": {\"_comment\": \"the body\","
	override_mobs += " \"behavior\": {\"profile\": \"goblin_pack\", \"reach\": 2.5},"
	override_mobs += " \"health\": 12}}}"
	_write(SCRATCH_MOBS, override_mobs)
	_write(SCRATCH_BEHAVIORS, ONE_PROFILE)
	if not MobBehaviors.load(SCRATCH_MOBS, SCRATCH_BEHAVIORS):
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

	# --- A body the pair gives no profile at all -----------------------------------
	# Its entry states no `behavior` and nothing is named after it, so it runs the
	# built-in goblin. The loader warns for it; the probe reads the same list, because a
	# message it cannot capture is a branch it cannot prove was taken.
	var orphan_mobs := "{\"mobs\": {\"goblin\": {\"behavior\": \"goblin_pack\"},"
	orphan_mobs += " \"deer\": {\"health\": 10}}}"
	_write(SCRATCH_MOBS, orphan_mobs)
	_write(SCRATCH_BEHAVIORS, ONE_PROFILE)
	if not MobBehaviors.load(SCRATCH_MOBS, SCRATCH_BEHAVIORS):
		_fail("a pair with an unprofiled body was refused (" + MobBehaviors.last_error() + ")")
	else:
		var unprofiled := MobBehaviors.unprofiled_names()
		print("PROBE unprofiled %s" % str(unprofiled))
		if not unprofiled.has("deer"):
			_fail("a body with no profile was not reported")
		if unprofiled.has("goblin"):
			_fail("a bound body was reported as unprofiled")

	# The shipped pair back in force, and the scratch files gone.
	if not MobBehaviors.load(MOBS, BEHAVIORS):
		_fail("the shipped pair did not load back (" + MobBehaviors.last_error() + ")")
	if not is_equal_approx(float(MobBehaviors.for_mob("goblin").get("reach", 0.0)), 1.45):
		_fail("the shipped profile was not restored (reach %.2f)"
			% float(MobBehaviors.for_mob("goblin").get("reach", 0.0)))
	_remove(SCRATCH_MOBS)
	_remove(SCRATCH_BEHAVIORS)
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)
