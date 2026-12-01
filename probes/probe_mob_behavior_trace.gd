extends SceneTree
## Headless check of the goblin's decision layer, on the REAL body with a stub world: the
## same fixed cases, the same ticks, the same answers. This is the regression the refactor
## is judged by -- `probe_goblin_fight`, `probe_goblin_flee`, `probe_goblin_loot`,
## `probe_mob_push`, `probe_mob_crowd` and `probe_mob_attributes` are the other half of it.
##
## Nothing here uses the planner (`_job` is held at 1, so `walk_to` is never asked and no RNG
## is spent), no frame is awaited inside a case, and the body's physics is off. So the trace
## is a table a diff can be read off, not a sample of a run.
##
##   probes/probe_mob_behavior_trace.gd
##   (Godot --headless --path <project> --script res://probes/probe_mob_behavior_trace.gd)

const MOBS := "res://data/mobs.json"
const BEHAVIORS := "res://data/behaviors.json"

## A body with no world in it: the feet, and which cells are solid.
const STUB_SCRIPT := """extends RefCounted
var feet := Vector3.ZERO
var solid := {}
func get_tick_position() -> Vector3:
	return feet
func get_position() -> Vector3:
	return feet
func is_in_water() -> bool:
	return false
func is_on_ground() -> bool:
	return true
func get_velocity() -> Vector3:
	return Vector3.ZERO
func is_solid_at(x: int, y: int, z: int) -> bool:
	return solid.has(Vector3i(x, y, z))
func is_liquid_at(_x: int, _y: int, _z: int) -> bool:
	return false
func get_tick_count() -> int:
	return 0
func consume_damage() -> float:
	return 0.0
func reset(at: Vector3) -> void:
	feet = at
func step(_delta: float, _wish: Vector3, _jump: bool, _sprint: bool, _sneak: bool, _yaw: float,
		_speed: float) -> void:
	pass
"""

## A target that can die, so the "stale target" case is a real one.
const ENEMY_SCRIPT := """extends Node3D
var dead := false
var health := 20.0
func is_dead() -> bool:
	return dead
func get_health() -> float:
	return health
func set_health(value: int) -> void:
	health = float(value)
"""

var ok := true
var stage: Node3D
var sim: RefCounted


func _initialize() -> void:
	_run()


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _stub(script_text: String, base: Object) -> Object:
	var script := GDScript.new()
	script.source_code = script_text
	script.reload()
	base.set_script(script)
	return base


## One body on the stub, at `at`, with the planner held so no re-plan is asked for.
func _body(at: Vector3) -> Goblin:
	sim.set("feet", at)
	var body := Goblin.new()
	body.name = "Goblin"
	body.position = at
	stage.add_child(body)
	# Nothing is stepped: the sim is a stub, and a physics tick would ask it for a world.
	body.set_physics_process(false)
	body.set_process(false)
	body.set("_sim", sim)
	# A plan in flight: `walk_to` is never called, so no RNG is spent and the trace is a table.
	body.set("_job", 1)
	body.set("_repath_ticks", 10)
	return body


## The line a case prints and the state a check reads, in one place: a case that is not the
## table-driven `_case` (two ticks on one body, a body stepped rather than fought) still prints the
## same columns, so the trace stays one diff-able table.
func _trace(label: String, body: Goblin) -> Dictionary:
	var out := {
		"profile": String(body.get("_behavior")),
		"fleeing": bool(body.get("_fleeing")),
		"reach": bool(body.get("_in_reach")),
		"closing": bool(body.get("_closing")),
		"state": String(body.get("speed_state")),
		"enemy": body.get("_enemy") != null,
		"health": float(body.get("_health")),
	}
	print("PROBE trace %-12s profile=%-14s state=%-8s fleeing=%s reach=%s closing=%s enemy=%s"
		% [label, out["profile"], out["state"], str(out["fleeing"]), str(out["reach"]),
			str(out["closing"]), str(out["enemy"])])
	return out


## One case: a fresh body, one tick of the fight, and the state it left behind.
func _case(label: String, profile: String, at: Vector3, enemy_at: Variant, health: float,
		extra: Dictionary = {}) -> Dictionary:
	var body := _body(at)
	if profile != "":
		body.set("_behavior", profile)
	body.set("_health", health)
	body.set("_max_health", 12.0)
	body.set("_anger_ticks", 400)
	var enemy: Node3D = null
	if enemy_at != null:
		enemy = _stub(ENEMY_SCRIPT, Node3D.new()) as Node3D
		enemy.name = "Target"
		stage.add_child(enemy)
		enemy.position = enemy_at
	body.set("_enemy", enemy)
	for key in extra.keys():
		if key == "_provoke":
			body.call("provoke", extra[key])
			continue
		body.set(key, extra[key])
	# A transform set this frame is not readable this frame.
	await process_frame
	body.call("_update_enemy", 1)
	var out := _trace(label, body)
	body.queue_free()
	if enemy != null:
		enemy.queue_free()
	return out


func _check(out: Dictionary, key: String, want: Variant, where: String) -> void:
	if out.get(key) != want:
		_fail("%s: %s is %s, not %s" % [where, key, str(out.get(key)), str(want)])


func _run() -> void:
	if not MobBehaviors.load(MOBS, BEHAVIORS):
		print("PROBE FAIL: the shipped pair did not load (%s)" % MobBehaviors.last_error())
		quit(1)
		return
	seed(1)
	stage = Node3D.new()
	stage.name = "Stage"
	root.add_child(stage)
	sim = _stub(STUB_SCRIPT, RefCounted.new())
	var here := Vector3(0.5, 64.0, 0.5)

	# --- 1. Always hostile: a target in sight is pursued, and a blow lands in reach
	var hunt := await _case("pursue", "", here, Vector3(5.5, 64.0, 0.5), 12.0)
	_check(hunt, "fleeing", false, "pursue")
	_check(hunt, "reach", false, "pursue")
	_check(hunt, "closing", false, "pursue")
	_check(hunt, "state", "chasing", "pursue")
	# 1.2 blocks: inside the reach (1.45) and past the stop distance (0.9), so it swings
	# AND still takes the last pace. Inside 0.9 it stands and swings, which is `closing`
	# false and is the `hurt-fight` case below.
	var fight := await _case("fight", "", here, Vector3(1.7, 64.0, 0.5), 12.0)
	_check(fight, "reach", true, "fight")
	_check(fight, "closing", true, "fight")

	# --- 2. The leash: past its follow range the fight is dropped, not followed
	var leash := await _case("leash", "", here, Vector3(40.5, 64.0, 0.5), 12.0)
	_check(leash, "enemy", false, "leash")
	_check(leash, "state", "idle", "leash")

	# --- 3. Flee: below its threshold it runs away, and the run gives up its route
	var run := await _case("flee", "", here, Vector3(3.5, 64.0, 0.5), 2.0)
	_check(run, "fleeing", true, "flee")
	_check(run, "state", "fleeing", "flee")
	_check(run, "closing", true, "flee")
	# ...and a hit ABOVE the threshold is a fight, not a rout: four half-hearts is the line.
	var hurt := await _case("hurt-fight", "", here, Vector3(1.4, 64.0, 0.5), 5.0)
	_check(hurt, "fleeing", false, "above the threshold")
	_check(hurt, "reach", true, "above the threshold")
	# ...and a body that gets back ABOVE its threshold stops running. This is the one deliberate
	# change the refactor makes to the goblin (see docs/mob-behavior.md), so it is pinned on the
	# BODY, not only in the policy: two ticks on the same body, because the flag is the body's.
	var recover := _body(here)
	recover.set("_health", 2.0)
	recover.set("_max_health", 12.0)
	recover.set("_anger_ticks", 400)
	var runner := _stub(ENEMY_SCRIPT, Node3D.new()) as Node3D
	runner.name = "Runner"
	stage.add_child(runner)
	runner.position = Vector3(3.5, 64.0, 0.5)
	recover.set("_enemy", runner)
	await process_frame
	recover.call("_update_enemy", 1)
	var ran := bool(recover.get("_fleeing"))
	recover.set("_health", 6.0)
	recover.call("_update_enemy", 1)
	var healed := _trace("healed", recover)
	if not ran:
		_fail("healed: the body did not run at two half-hearts (%s)" % healed["state"])
	_check(healed, "fleeing", false, "healed over its threshold")
	_check(healed, "state", "chasing", "healed over its threshold")
	recover.queue_free()
	runner.queue_free()

	# --- 4. Conditional hostile: fed ends it, and the goblin has no such flag
	var fed := await _case("wolf-fed", "wolf_pack", here, Vector3(2.5, 64.0, 0.5), 12.0,
		{"_fed": true})
	_check(fed, "enemy", false, "fed wolf")
	_check(fed, "state", "idle", "fed wolf")
	var goblin_fed := await _case("goblin-fed", "", here, Vector3(2.5, 64.0, 0.5), 12.0,
		{"_fed": true})
	_check(goblin_fed, "enemy", true, "fed goblin")
	_check(goblin_fed, "state", "chasing", "fed goblin")

	# --- 5. A passive body: it never takes a target, and a hit makes it run
	var deer := await _case("deer-hit", "deer_herd", here, null, 2.0,
		{"_provoke": Vector3(4.5, 64.0, 0.5)})
	_check(deer, "fleeing", true, "deer that was hit")
	_check(deer, "state", "fleeing", "deer that was hit")
	_check(deer, "enemy", false, "deer that was hit")
	var calm := await _case("deer-calm", "deer_herd", here, Vector3(2.5, 64.0, 0.5), 12.0,
		{"_provoke": Vector3(4.5, 64.0, 0.5)})
	_check(calm, "enemy", false, "deer above its threshold")
	_check(calm, "state", "idle", "deer above its threshold")

	# --- 6. A dead target is not followed: the body gives up and forgets the hit
	var dead_target := _stub(ENEMY_SCRIPT, Node3D.new()) as Node3D
	dead_target.name = "Dead"
	dead_target.dead = true
	stage.add_child(dead_target)
	dead_target.position = Vector3(1.2, 64.0, 0.5)
	var dead := await _case("dead-target", "", here, null, 12.0, {"_enemy": dead_target})
	_check(dead, "reach", false, "dead target")
	_check(dead, "enemy", false, "dead target")
	dead_target.queue_free()

	# --- 7. Territorial: out of its place it walks back instead of following
	var posted := await _case("guard-home", "guard_post", here, Vector3(2.5, 64.0, 0.5), 12.0,
		{"_has_home": true, "_home": Vector3(40.5, 64.0, 0.5)})
	_check(posted, "state", "idle", "guard out of its radius")
	# ...and the target it had is not dropped on the way there: the walk home is what ends it.
	_check(posted, "enemy", true, "guard out of its radius")
	var at_post := await _case("guard-post", "guard_post", here, Vector3(1.2, 64.0, 0.5), 12.0,
		{"_has_home": true, "_home": Vector3(2.5, 64.0, 0.5)})
	_check(at_post, "reach", true, "guard at its post")

	# --- 9. The movement axis is consumed where the wish is made: the same body, the same enemy
	# inside its reach, one walks at it and one is planted. `stone_sentinel` is the file's stationary
	# profile; nothing about the body changes but the axis it carries.
	var near := _stub(ENEMY_SCRIPT, Node3D.new()) as Node3D
	near.name = "Near"
	stage.add_child(near)
	near.position = Vector3(1.7, 64.0, 0.5)
	var mover := _body(here)
	mover.set("_job", 0)
	mover.set("_anger_ticks", 400)
	mover.set("_enemy", near)
	await process_frame
	mover.call("_update_enemy", 1)
	mover.call("_steer")
	var walked := (mover.get("_wish") as Vector3).length()
	var stone := _body(here)
	stone.set("_behavior", "stone_sentinel")
	stone.set("_job", 0)
	stone.set("_anger_ticks", 400)
	stone.set("_enemy", near)
	await process_frame
	stone.call("_update_enemy", 1)
	# The DECISION first: `_steer` spends it, and for a body that cannot move it retires it with
	# the plan, so `_closing` after the steer is the body's answer and not the policy's.
	var pressed := bool(stone.get("_closing"))
	stone.call("_steer")
	var planted := (stone.get("_wish") as Vector3).length()
	print("PROBE trace %-12s ground_wish=%.2f stationary_wish=%.2f press=%s"
		% ["movement", walked, planted, str(pressed)])
	if walked <= 0.0:
		_fail("movement: a ground body in reach did not walk at its target")
	if planted != 0.0:
		_fail("movement: a stationary body wished %.2f at its target" % planted)
	if not pressed:
		_fail("movement: the stationary body did not decide to close")
	mover.queue_free()
	stone.queue_free()
	near.queue_free()

	# --- 10. The profiles are what the file says, not a branch on the mob's name
	var zombie := MobBehaviors.for_mob("zombie_pursuer")
	print("PROBE profile zombie=%s activity=%s" % [zombie.get("disposition", ""),
		str(zombie.get("activity", []))])
	if (zombie.get("activity", []) as Array).has("ambient"):
		_fail("the zombie pursuer has an ambient half")
	var guard := MobBehaviors.for_mob("guard_post")
	if String(guard.get("territory", "")) != "guard_post":
		_fail("the guard has no post in its data")
	var wolf := MobBehaviors.for_mob("wolf_pack")
	if String(wolf.get("disposition", "")) != "conditional_hostile":
		_fail("the wolf is not a conditional hostile in its data")
	if not (wolf.get("suppressed_by", []) as Array).has("fed"):
		_fail("the wolf does not stop for being fed")
	# The goblin ran all of the above through the same function, with no branch naming it.
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)
