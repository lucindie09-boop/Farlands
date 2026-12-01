extends SceneTree
## Headless check of the six behaviour cases, from the SHIPPED profiles: the policy
## answers what a body would do, with no world, no scene and no RNG.
##
## The function is pinned by `tests/test_mob_behavior_policy.cpp`; what this adds is the
## data half -- that the file's own profiles are the ones the axes describe, so a wolf
## that stops being hostile when fed is a wolf in `data/behaviors.json` and not a class.
##
##   probes/probe_mob_behavior_policy.gd
##   (Godot --headless --path <project> --script res://probes/probe_mob_behavior_policy.gd)

const MOBS := "res://data/mobs.json"
const BEHAVIORS := "res://data/behaviors.json"

var ok := true


func _initialize() -> void:
	_run()


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


## One body's state, as the policy reads it: what a caller has already asked the world.
func _state(gap: float, health: float = 12.0, max_health: float = 12.0) -> Dictionary:
	return {
		"health": health, "max_health": max_health, "follow_range": 35.0,
		"has_target": true, "target_dead": false, "sees": true, "wet": false,
		"has_route": false, "gap": gap, "away": gap, "dy": 0.0, "anger_ticks": 400,
	}


func _decide(profile: String, state: Dictionary) -> Dictionary:
	var answer := MobBehaviors.decide(profile, state)
	if answer.is_empty():
		_fail("no decision for " + profile)
	return answer


func _check(answer: Dictionary, key: String, want: Variant, where: String) -> void:
	if answer.get(key) != want:
		_fail("%s: %s is %s, not %s" % [where, key, str(answer.get(key)), str(want)])


func _run() -> void:
	if not MobBehaviors.load(MOBS, BEHAVIORS):
		print("PROBE FAIL: the shipped pair did not load (%s)" % MobBehaviors.last_error())
		quit(1)
		return

	# --- 1. Always hostile: it takes a target, pursues it, and gives up outside the leash
	var hunt := _decide("goblin_pack", _state(5.0))
	print("PROBE hostile: gap=5.0 mode=%s reach=%s press=%s may_target=%s leash=%.0f"
		% [hunt.get("mode"), str(hunt.get("in_reach")), str(hunt.get("press")),
			str(hunt.get("may_target")), float(hunt.get("leash", 0.0))])
	_check(hunt, "mode", "pursue", "hostile")
	_check(hunt, "may_target", true, "hostile")
	_check(hunt, "give_up", false, "hostile")
	_check(hunt, "in_reach", false, "hostile")
	if not is_equal_approx(float(hunt.get("leash", 0.0)), 35.0):
		_fail("the goblin's leash is not its follow range (%.1f)" % float(hunt.get("leash", 0.0)))
	var leash := _decide("goblin_pack", _state(40.0))
	print("PROBE hostile: gap=40.0 mode=%s give_up=%s" % [leash.get("mode"), str(leash.get("give_up"))])
	_check(leash, "give_up", true, "hostile past the leash")
	_check(leash, "mode", "idle", "hostile past the leash")
	var fight := _decide("goblin_pack", _state(1.0))
	print("PROBE hostile: gap=1.0 mode=%s reach=%s press=%s"
		% [fight.get("mode"), str(fight.get("in_reach")), str(fight.get("press"))])
	_check(fight, "mode", "fight", "hostile in reach")
	_check(fight, "in_reach", true, "hostile in reach")

	# --- 2. Neutral: it ignores everything until it is attacked -------------------
	var quiet := _state(2.0)
	quiet["has_target"] = false
	var ignored := _decide("guard_post", quiet)
	print("PROBE neutral: nothing mode=%s may_target=%s" % [ignored.get("mode"),
		str(ignored.get("may_target"))])
	_check(ignored, "may_target", false, "neutral unprovoked")
	_check(ignored, "mode", "idle", "neutral unprovoked")
	var provoked := quiet
	provoked["provoked"] = true
	_check(_decide("guard_post", provoked), "may_target", true, "neutral provoked")
	var answer := _decide("guard_post", _state(1.0))
	print("PROBE neutral: gap=1.0 mode=%s reach=%s" % [answer.get("mode"),
		str(answer.get("in_reach"))])
	_check(answer, "may_target", true, "neutral that was hit")
	var over := _state(1.0)
	over["anger_ticks"] = 0
	var disengaged := _decide("guard_post", over)
	print("PROBE neutral: anger=0 mode=%s give_up=%s" % [disengaged.get("mode"),
		str(disengaged.get("give_up"))])
	_check(disengaged, "give_up", true, "neutral after the anger")
	# A neutral that never retaliates is a passive body with a different name: the file's
	# own guard retaliates, which is what makes it a guard.
	if not bool(MobBehaviors.profile("guard_post").get("reactions", {}).get("retaliate", false)):
		_fail("the shipped guard does not retaliate")

	# --- 3. Conditional hostile: hostile by default, and feeding ends it ----------
	var wolf := _decide("wolf_pack", _state(2.0))
	print("PROBE conditional: mode=%s may_target=%s suppressed=%s"
		% [wolf.get("mode"), str(wolf.get("may_target")), str(wolf.get("suppressed"))])
	_check(wolf, "may_target", true, "wolf that is not fed")
	_check(wolf, "suppressed", false, "wolf that is not fed")
	var fed := _state(2.0)
	fed["fed"] = true
	var fed_answer := _decide("wolf_pack", fed)
	print("PROBE conditional: fed mode=%s may_target=%s suppressed=%s give_up=%s"
		% [fed_answer.get("mode"), str(fed_answer.get("may_target")),
			str(fed_answer.get("suppressed")), str(fed_answer.get("give_up"))])
	_check(fed_answer, "suppressed", true, "fed wolf")
	_check(fed_answer, "may_target", false, "fed wolf")
	_check(fed_answer, "give_up", true, "fed wolf")
	var tamed := _state(2.0)
	tamed["tamed"] = true
	_check(_decide("wolf_pack", tamed), "may_target", false, "tamed wolf")
	# The goblin has no feeding rule, so the same state is a fight: the axis is the
	# file's, not the policy's.
	_check(_decide("goblin_pack", fed), "may_target", true, "fed goblin")

	# --- 4. Flee: it leaves below its threshold, and can re-enter above it --------
	# The deer is passive at 60% of twelve, so it runs at seven half-hearts and stands
	# at eight: it never took the target, which is what makes it a run and not a rout.
	var run := _decide("deer_herd", _state(3.0, 7.0))
	print("PROBE flee: health=7.0 mode=%s flee=%s may_target=%s at=%.1f"
		% [run.get("mode"), str(run.get("flee")), str(run.get("may_target")),
			float(run.get("flee_at", 0.0))])
	_check(run, "flee", true, "deer at 7 health")
	_check(run, "mode", "flee", "deer at 7 health")
	_check(run, "may_target", false, "deer that is running")
	if not is_equal_approx(float(run.get("flee_at", 0.0)), 7.2):
		_fail("the deer's threshold is not 60%% of its bar (%.2f)" % float(run.get("flee_at", 0.0)))
	var healed := _decide("deer_herd", _state(3.0, 11.0))
	print("PROBE flee: health=11.0 mode=%s flee=%s" % [healed.get("mode"), str(healed.get("flee"))])
	_check(healed, "flee", false, "deer at 11 health")
	var far := _state(3.0, 2.0)
	far["away"] = 30.0
	_check(_decide("deer_herd", far), "give_up", true, "deer that ran far enough")
	# The goblin runs at four, which is the script's own constant.
	var goblin_run := _decide("goblin_pack", _state(3.0, 3.0))
	print("PROBE flee: goblin health=3.0 flee=%s at=%.1f mode=%s"
		% [str(goblin_run.get("flee")), float(goblin_run.get("flee_at", 0.0)),
			goblin_run.get("mode")])
	_check(goblin_run, "flee", true, "goblin at 3 health")
	_check(_decide("goblin_pack", _state(1.0, 5.0)), "flee", false, "goblin at 5 health")

	# --- 5. Territorial: it engages inside its radius and returns outside it ------
	var inside := _state(1.0)
	inside["has_home"] = true
	inside["home_distance"] = 3.0
	var posted := _decide("guard_post", inside)
	print("PROBE territory: home=3.0 mode=%s home=%s reach=%s"
		% [posted.get("mode"), str(posted.get("home")), str(posted.get("in_reach"))])
	_check(posted, "home", false, "guard at its post")
	_check(posted, "in_reach", true, "guard at its post")
	var away := _state(20.0)
	away["has_home"] = true
	away["home_distance"] = 40.0
	var returning := _decide("guard_post", away)
	print("PROBE territory: home=40.0 mode=%s home=%s give_up=%s"
		% [returning.get("mode"), str(returning.get("home")), str(returning.get("give_up"))])
	_check(returning, "home", true, "guard out of its radius")
	_check(returning, "mode", "home", "guard out of its radius")
	_check(returning, "give_up", true, "guard out of its radius")
	# The goblin has no territory, so the same state is a chase: the axis is the file's.
	_check(_decide("goblin_pack", away), "home", false, "goblin out of its radius")

	# --- 6. Transitions: no oscillation, no parked body targeting, no dead target --
	var dead := _state(1.0)
	dead["target_dead"] = true
	var gone := _decide("zombie_pursuer", dead)
	print("PROBE transition: dead mode=%s give_up=%s reach=%s"
		% [gone.get("mode"), str(gone.get("give_up")), str(gone.get("in_reach"))])
	_check(gone, "give_up", true, "a dead target")
	_check(gone, "in_reach", false, "a dead target")
	var parked := _state(1.0)
	parked["has_target"] = false
	for profile in ["deer_herd", "bat_swarm"]:
		var still := _decide(profile, parked)
		print("PROBE transition: %s parked may_target=%s" % [profile, str(still.get("may_target"))])
		_check(still, "may_target", false, profile + " parked")
	# The same state answers the same thing twice, which is what makes a trace
	# reproducible: the policy reads the profile and the state and nothing else.
	var once := _decide("wolf_pack", _state(3.0, 3.0))
	var twice := _decide("wolf_pack", _state(3.0, 3.0))
	for key in once.keys():
		if once[key] != twice[key]:
			_fail("the same state answered two different %s values" % key)

	# --- The activity mask: a pursuer is a pursuer, and a looter is a looter ------
	var zombie := _decide("zombie_pursuer", _state(4.0))
	print("PROBE activity: zombie mode=%s wander=%s loot=%s shout=%s"
		% [zombie.get("mode"), str(zombie.get("wander")), str(zombie.get("loot")),
			str(zombie.get("shout"))])
	_check(zombie, "wander", false, "zombie")
	_check(zombie, "loot", false, "zombie")
	var goblin := _decide("goblin_pack", _state(4.0))
	_check(goblin, "wander", true, "goblin")
	_check(goblin, "loot", true, "goblin")
	_check(goblin, "shout", true, "goblin")
	var bat := _decide("bat_swarm", _state(4.0))
	_check(bat, "may_target", false, "bat")

	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)
