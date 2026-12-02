#include "doctest.h"

#include "core/mob_attributes.hpp"
#include "core/mob_behavior.hpp"
#include "godot_bindings/goblin_config.hpp"

#include <fstream>
#include <sstream>
#include <string>

using namespace VoxelEngine;

namespace {

std::string read_data_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return {};
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// The smallest pair that loads: two mobs, each naming the profile it runs in its
// own entry, and the profiles those names resolve to.
const char* kMobs = R"({"mobs": {
  "goblin": { "behavior": "goblin_pack",
              "health": 12, "damage": 2, "speed": 0.30, "follow_range": 35 },
  "wolf": { "behavior": { "profile": "wolf_pack", "reach": 1.7 },
            "health": 20, "damage": 3, "speed": 0.28, "follow_range": 30 }
}})";

const char* kBehaviors = R"({
  "profiles": {
    "goblin_pack": { "disposition": "hostile", "group": "pack",
                     "reactions": { "call_for_help": true,
                                    "flee": { "health": 4.0, "distance": 16 } } },
    "wolf_pack": { "disposition": "conditional_hostile", "group": "pack",
                   "reach": 1.6,
                   "feeding": { "hostility_suppressed_by": ["fed", "tamed"] },
                   "reactions": { "flee": { "enabled": true, "health_fraction": 0.2 } } }
  }
})";

// Every case below leaves the two registries on a known configuration, so one
// case's staging cannot decide what the next one reads.
void reset_config() {
    std::string error;
    CHECK(load_mob_config(kMobs, kBehaviors, &error));
}

} // namespace

TEST_CASE("a profile states what it changes and defaults to the goblin's own numbers") {
    BehaviorSet set;
    std::string error;
    CHECK(parse_behaviors_json(kBehaviors, set, &error));
    CHECK(error.empty());
    // A behaviour file is a library of PROFILES: two, however many mobs name
    // them. The wolf's resolved copy is the pair load's (below), because the
    // override lives in the mob's own entry.
    CHECK(set.profile_count() == 2);

    // The shared profile: what the file states, and the goblin's number for every
    // field it does not. The defaults ARE the goblin's, which is what makes a
    // profile that states only its disposition a wolf-shaped goblin.
    const BehaviorProfile* goblin = set.profile("goblin_pack");
    CHECK(goblin != nullptr);
    if (goblin != nullptr) {
        CHECK(goblin->disposition == Disposition::Hostile);
        CHECK(goblin->group == Grouping::Pack);
        CHECK(goblin->territory == Territory::None);
        CHECK(goblin->movement == Movement::Ground);
        CHECK(goblin->activity == kAllActivity);
        CHECK(goblin->retaliate);
        CHECK(goblin->call_for_help);
        CHECK(goblin->flee);
        CHECK(goblin->flee_health == doctest::Approx(4.0f));
        CHECK(goblin->flee_distance == doctest::Approx(16.0f));
        CHECK(goblin->reach == doctest::Approx(1.45f));  // not stated: the default
        CHECK(goblin->leash == doctest::Approx(0.0f));   // 0 is "the body's own"
    }

    // Every default is the goblin's own constant, so a file that states nothing
    // but `disposition` runs the body the script was tuned with.
    BehaviorProfile defaults;
    CHECK(defaults.reach == doctest::Approx(goblin_cfg::kChaseReach));
    CHECK(defaults.reach_slack == doctest::Approx(goblin_cfg::kChaseSlack));
    CHECK(defaults.stop_distance == doctest::Approx(goblin_cfg::kChaseStop));
    CHECK(defaults.close_gap == doctest::Approx(goblin_cfg::kChaseCloseGap));
    CHECK(defaults.press_rise == doctest::Approx(goblin_cfg::kClimbRise));
    CHECK(defaults.aggro_range == doctest::Approx(goblin_cfg::kAggroRange));
    CHECK(defaults.flee_health == doctest::Approx(goblin_cfg::kFleeHealth));
    CHECK(defaults.flee_distance == doctest::Approx(goblin_cfg::kFleeDistance));
    CHECK(defaults.flee_radius == doctest::Approx(goblin_cfg::kFleeRadius));
}

TEST_CASE("a shared profile and a per-mob override are one profile and one copy") {
    reset_config();
    const BehaviorSet& set = BehaviorRegistry::get_instance().active();
    // The mob that states nothing runs the shared profile: no copy of its own.
    const BehaviorProfile* goblin = set.for_mob("goblin");
    CHECK(goblin != nullptr);
    if (goblin != nullptr) CHECK(goblin->name == "goblin_pack");
    // The mob with an override gets a resolved copy, named after itself, and the
    // shared profile is untouched: one profile that five mobs state one field of
    // is five copies, not five rewrites of the shared one.
    const BehaviorProfile* wolf = set.for_mob("wolf");
    CHECK(wolf != nullptr);
    if (wolf != nullptr) {
        CHECK(wolf->name == "wolf");
        CHECK(wolf->reach == doctest::Approx(1.7f));
        CHECK(wolf->disposition == Disposition::ConditionalHostile);
        CHECK(wolf->suppressed_by ==
              static_cast<uint8_t>(static_cast<uint8_t>(Suppressor::Fed) |
                                   static_cast<uint8_t>(Suppressor::Tamed)));
        // A share of the bar, resolved at use and not at parse: the wolf's max
        // health is data/mobs.json's.
        CHECK(wolf->flee_form == kFleeFraction);
        CHECK(wolf->flee_threshold(20.0f) == doctest::Approx(4.0f));
        CHECK(wolf->flee_threshold(10.0f) == doctest::Approx(2.0f));
    }
    const BehaviorProfile* shared = set.profile("wolf_pack");
    CHECK(shared != nullptr);
    if (shared != nullptr) CHECK(shared->reach == doctest::Approx(1.6f));

    // A comment inside a mob's own entry is skipped like every other data file's.
    std::string why;
    CHECK_MESSAGE(load_mob_config(
                      R"({"mobs": {"goblin": {"_comment": "the body", "behavior": "goblin_pack"}}})",
                      kBehaviors, &why),
                  why);
    // `{"profile": name}` with nothing else is the long spelling of the name, so it
    // binds the shared profile rather than making a copy of it.
    CHECK_MESSAGE(load_mob_config(R"({"mobs": {"goblin": {"behavior": {"profile": "goblin_pack"}}}})",
                                  kBehaviors, &why),
                  why);
    const BehaviorProfile* plain = BehaviorRegistry::get_instance().for_mob("goblin");
    CHECK(plain != nullptr);
    if (plain != nullptr) CHECK(plain->name == "goblin_pack");
    reset_config();
}

TEST_CASE("a behaviour file that cannot be a body is refused, naming the field") {
    reset_config();
    auto refuses = [&](const char* text, const char* field) {
        BehaviorSet set;
        std::string why;
        INFO(text);
        INFO(why);
        CHECK_FALSE(parse_behaviors_json(text, set, &why));
        INFO(why);
        CHECK(why.find(field) != std::string::npos);
    };
    // Missing required field, unknown profile, bad range, unresolved reference,
    // duplicate key, duplicate answer, and two axes that disagree.
    refuses(R"({"profiles": {"a": {"reach": 2}}})", "disposition");
    refuses(R"({"profiles": {"a": {"disposition": "sleepy"}}})", "disposition");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "reach": 0}}})", "reach");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "reach": -1}}})", "reach");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "leash": -2}}})", "leash");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "close_gap": -1}}})", "close_gap");
    refuses(R"({"profiles": {"a": {"disposition": "hostile",
                                   "reactions": {"flee": {"health": 4, "health_fraction": 0.5}}}}})",
            "one threshold");
    refuses(R"({"profiles": {"a": {"disposition": "hostile",
                                   "reactions": {"flee": {"enabled": true, "health": 0}}}}})",
            "flee");
    refuses(R"({"profiles": {"a": {"disposition": "hostile",
                                   "reactions": {"flee": {"health_fraction": 2.0}}}}})",
            "health_fraction");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "territory": "home_radius"}}})",
            "home_radius");
    refuses(R"({"profiles": {"a": {"disposition": "passive", "retaliate": true}}})", "retaliate");
    // A passive body's own retaliate default is the goblin's (true), so the fun
    // comes first: the activity is the axis under test, and the file states the
    // retaliation off to leave one mistake in it.
    refuses(R"({"profiles": {"a": {"disposition": "passive", "retaliate": false,
                                   "activity": ["pursuer"]}}})",
            "activity");
    refuses(R"({"profiles": {"a": {"disposition": "hostile",
                                   "feeding": {"suppressed_by": ["fed"]}}}})",
            "suppressed_by");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "wings": 2}}})", "wings");
    // Hunting is acquisition, so a disposition that cannot take a target without a hit cannot
    // state it: the body would scan at its aggro range and never be allowed to act.
    refuses(R"({"profiles": {"a": {"disposition": "passive", "retaliate": false,
                                   "activity": ["ambient"], "hunts": true}}})",
            "hunts");
    refuses(R"({"profiles": {"a": {"disposition": "neutral", "hunts": true}}})", "hunts");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "reach": "far"}}})", "reach");
    refuses(R"({"profiles": {"a": {"disposition": "hostile", "group": "tribe"}}})", "group");
    refuses(R"({"profiles": {"a": {"disposition": "hostile",
                                   "feeding": {"suppressed_by": ["fed", "fed"]}}}})",
            "flag twice");
    refuses(R"({"profiles": {"a": {"disposition": "hostile",
                                   "reactions": {"flee": {"health": 2, "wings": 1}}}}})",
            "wings");
    // The bindings are the mobs' own: a `mobs` map left in the behaviours file is
    // refused rather than ignored, because a silent no-op is a file whose author
    // believes it assigns behaviour.
    refuses(R"({"profiles": {"a": {"disposition": "hostile"}},
                 "mobs": {"a": "nothing"}})", "mobs");
    refuses(R"({"mobs": {}})", "profiles");
    // A duplicate key is not JSON: the reader refuses it rather than letting the
    // last one win, which is what a half-finished rename almost always is.
    refuses(R"({"profiles": {"a": {"disposition": "hostile"},
                              "a": {"disposition": "passive"}}})", "JSON");
    refuses("not json", "JSON");

    // A mob's `behavior` is the other half of the pair, so its refusals go through
    // the pair: a name nothing defines, a missing `profile`, an override path that
    // is not a field, an override that is not a body, and a resolved copy that
    // would shadow a profile.
    auto refuses_pair = [&](const char* mobs_text, const char* behaviors_text,
                            const char* field) {
        std::string why;
        INFO(mobs_text);
        INFO(behaviors_text);
        CHECK_FALSE(load_mob_config(mobs_text, behaviors_text, &why));
        INFO(why);
        CHECK(why.find(field) != std::string::npos);
    };
    const char* kOneProfile = R"({"profiles": {"goblin_pack": {"disposition": "hostile"}}})";
    refuses_pair(R"({"mobs": {"ghost": {"behavior": "nothing"}}})", kOneProfile, "nothing");
    refuses_pair(R"({"mobs": {"goblin": {"behavior": {"reach": 2}}}})", kOneProfile,
                 "profile");
    refuses_pair(
        R"({"mobs": {"goblin": {"behavior": {"profile": "goblin_pack", "wings": 1}}}})",
        kOneProfile, "wings");
    refuses_pair(
        R"({"mobs": {"goblin": {"behavior": {"profile": "goblin_pack", "reach": 0}}}})",
        kOneProfile, "reach");
    refuses_pair(R"({"mobs": {"goblin": {"behavior": {"profile": "goblin", "reach": 3}}}})",
                 R"({"profiles": {"goblin": {"disposition": "hostile"}}})", "shadow");
    // A misspelt key in the mob's own entry is the failure the whole move is about:
    // it is refused by name, not ignored into a body that runs the built-in goblin.
    refuses_pair(R"({"mobs": {"goblin": {"behaviour": "goblin_pack"}}})", kOneProfile,
                 "behaviour");
    // ...and a value that is neither a name nor an object (`null`, a number) is refused
    // by the same branch rather than read as a missing key.
    refuses_pair(R"({"mobs": {"goblin": {"behavior": null}}})", kOneProfile, "behavior");
    // ...and a file carried over from the old shape, whose changes sat under a
    // separate `overrides` key, is refused rather than half-honoured.
    refuses_pair(
        R"({"mobs": {"goblin": {"behavior": {"profile": "goblin_pack", "overrides": {"reach": 2}}}}})",
        kOneProfile, "overrides");
}

TEST_CASE("the pair loads all or nothing and keeps the last good configuration") {
    reset_config();
    const int64_t before = static_cast<int64_t>(MobRegistry::get_instance().mob_count());
    CHECK(before == 2);
    const BehaviorProfile* wolf = BehaviorRegistry::get_instance().for_mob("wolf");
    CHECK(wolf != nullptr);
    if (wolf != nullptr) CHECK(wolf->reach == doctest::Approx(1.7f));

    std::string error;
    // A mob whose `behavior` names a profile the behaviours file does not define:
    // the health it changed is refused with it, so the mobs are staged and
    // dropped rather than committed.
    CHECK_FALSE(load_mob_config(
        R"({"mobs": {"goblin": {"behavior": "nope", "health": 99}}})",
        R"({"profiles": {"goblin_pack": {"disposition": "hostile"}}})",
        &error));
    CHECK_MESSAGE(error.find("nope") != std::string::npos, error);
    // ...and neither half moved: the mobs are still what they were, and so are
    // the profiles. Half the mobs updated and half old is the state this exists
    // to prevent.
    CHECK(MobRegistry::get_instance().mob_count() == 2);
    const MobAttributes* goblin = MobRegistry::get_instance().find("goblin");
    CHECK(goblin != nullptr);
    if (goblin != nullptr) CHECK(goblin->health == doctest::Approx(12.0f));
    const BehaviorProfile* still = BehaviorRegistry::get_instance().for_mob("wolf");
    CHECK(still != nullptr);
    if (still != nullptr) CHECK(still->reach == doctest::Approx(1.7f));

    // A mob's own change to a profile that is not a body (a reach of zero) is
    // refused with the field named, and neither half moves.
    error.clear();
    CHECK_FALSE(load_mob_config(
        R"({"mobs": {"goblin": {"behavior": {"profile": "goblin_pack", "reach": 0}}}})",
        R"({"profiles": {"goblin_pack": {"disposition": "hostile", "group": "pack"}}})",
        &error));
    CHECK_MESSAGE(error.find("reach") != std::string::npos, error);
    const BehaviorProfile* untouched = BehaviorRegistry::get_instance().for_mob("goblin");
    CHECK(untouched != nullptr);
    if (untouched != nullptr) CHECK(untouched->reach == doctest::Approx(1.45f));

    // A malformed mobs file fails the same way, with the behaviours staged and
    // never committed.
    error.clear();
    CHECK_FALSE(load_mob_config(R"({"mobs": {"goblin": {"health": 0}}})", kBehaviors,
                                &error));
    CHECK(error.find("health") != std::string::npos);
    CHECK(MobRegistry::get_instance().find("goblin") != nullptr);
    CHECK(BehaviorRegistry::get_instance().for_mob("goblin") != nullptr);

    // And a sound pair DOES move both, which is what proves the checks above are
    // refusing the change rather than refusing everything.
    error.clear();
    CHECK(load_mob_config(
        R"({"mobs": {"goblin": {"behavior": "goblin", "health": 30}}})",
        R"({"profiles": {"goblin": {"disposition": "neutral"}}})", &error));
    CHECK(error.empty());
    const MobAttributes* changed = MobRegistry::get_instance().find("goblin");
    CHECK(changed != nullptr);
    if (changed != nullptr) CHECK(changed->health == doctest::Approx(30.0f));
    const BehaviorProfile* neutral = BehaviorRegistry::get_instance().for_mob("goblin");
    CHECK(neutral != nullptr);
    if (neutral != nullptr) CHECK(neutral->disposition == Disposition::Neutral);

    // The fallback's positive case: an entry with no `behavior` whose profile is
    // named after the mob runs that profile, with no binding at all.
    error.clear();
    CHECK_MESSAGE(load_mob_config(R"({"mobs": {"deer": {"health": 10}}})",
                                  R"({"profiles": {"deer": {"disposition": "neutral"}}})",
                                  &error),
                  error);
    const BehaviorProfile* named = BehaviorRegistry::get_instance().for_mob("deer");
    CHECK(named != nullptr);
    if (named != nullptr) CHECK(named->disposition == Disposition::Neutral);
    // ...and nothing is bound for it: the answer is the name, not a binding made up.
    CHECK(BehaviorRegistry::get_instance().active().mobs.empty());
    // A `behavior` that is neither a name nor an object is refused rather than read.
    error.clear();
    CHECK_FALSE(load_mob_config(R"({"mobs": {"goblin": {"behavior": 5}}})", kBehaviors, &error));
    CHECK_MESSAGE(error.find("behavior") != std::string::npos, error);
}

TEST_CASE("the built-in set is the goblin, and a missing behaviours file keeps it") {
    BehaviorRegistry::get_instance().reset_to_builtin();
    const BehaviorProfile* goblin = BehaviorRegistry::get_instance().for_mob("goblin");
    CHECK(goblin != nullptr);
    if (goblin != nullptr) {
        CHECK(goblin->name == "goblin");
        CHECK(goblin->disposition == Disposition::Hostile);
        CHECK(goblin->reach == doctest::Approx(goblin_cfg::kChaseReach));
        CHECK(goblin->flee_health == doctest::Approx(goblin_cfg::kFleeHealth));
    }
    // An absent file is the built-in set, not a failure: a build with no
    // behaviours.json is a goblin, and the mobs file's own `behavior` names have
    // no profiles to resolve against, so the built-in binding stands.
    std::string error;
    CHECK(load_mob_config(kMobs, "", &error));
    CHECK(error.empty());
    const BehaviorProfile* fallback = BehaviorRegistry::get_instance().for_mob("goblin");
    CHECK(fallback != nullptr);
    // ...and it is the BUILT-IN goblin: the mobs file's `behavior` names nothing the
    // absent behaviours file defines, so it is not honoured rather than failing the load.
    if (fallback != nullptr) CHECK(fallback->name == "goblin");
    CHECK(MobRegistry::get_instance().mob_count() == 2);
    // ...and a mob with no entry at all falls back to the profile named after it,
    // or to nothing, which its caller reads as the built-in defaults.
    CHECK(BehaviorRegistry::get_instance().for_mob("nothing_at_all") == nullptr);
    reset_config();
}

TEST_CASE("the shipped data/behaviors.json describes the goblin the script was tuned with") {
    // The file is the contract: these are the numbers `goblin_config.hpp` holds as
    // constants, so tuning one is a diff in both and this test is what makes the
    // second half of that diff deliberate rather than a silent behaviour change.
    const std::string mobs_text = read_data_file("data/mobs.json");
    const std::string behaviors_text = read_data_file("data/behaviors.json");
    CHECK_FALSE(mobs_text.empty());
    CHECK_FALSE(behaviors_text.empty());
    std::string error;
    CHECK_MESSAGE(load_mob_config(mobs_text, behaviors_text, &error), error);
    CHECK(error.empty());

    // The assignment is the mob's own: each body states its profile in the shipped
    // file, and there are the two the game spawns.
    CHECK(BehaviorRegistry::get_instance().active().mobs.size() == 2);
    const BehaviorProfile* goblin = BehaviorRegistry::get_instance().for_mob("goblin");
    CHECK(goblin != nullptr);
    if (goblin == nullptr) return;
    CHECK(goblin->name == "goblin_pack");
    CHECK(goblin->disposition == Disposition::Hostile);
    CHECK(goblin->movement == Movement::Ground);
    CHECK(goblin->group == Grouping::Pack);
    CHECK(goblin->territory == Territory::None);
    CHECK(goblin->activity == kAllActivity);
    CHECK(goblin->retaliate);
    // The goblin waits to be hit: it is hostile once it has a target, not a hunter that takes one
    // on sight (the zombie is the body that does).
    CHECK_FALSE(goblin->hunts);
    CHECK(goblin->call_for_help);
    CHECK(goblin->flee);
    CHECK(goblin->reach == doctest::Approx(goblin_cfg::kChaseReach));
    CHECK(goblin->reach_slack == doctest::Approx(goblin_cfg::kChaseSlack));
    CHECK(goblin->stop_distance == doctest::Approx(goblin_cfg::kChaseStop));
    CHECK(goblin->close_gap == doctest::Approx(goblin_cfg::kChaseCloseGap));
    CHECK(goblin->press_rise == doctest::Approx(goblin_cfg::kClimbRise));
    CHECK(goblin->aggro_range == doctest::Approx(goblin_cfg::kAggroRange));
    CHECK(goblin->flee_health == doctest::Approx(goblin_cfg::kFleeHealth));
    CHECK(goblin->flee_distance == doctest::Approx(goblin_cfg::kFleeDistance));
    CHECK(goblin->flee_radius == doctest::Approx(goblin_cfg::kFleeRadius));
    // `leash` and `call_radius` are 0 in the file, which is "the body's own":
    // its follow range and its alert box, both from data/mobs.json.
    CHECK(goblin->leash_distance(35.0f) == doctest::Approx(35.0f));
    CHECK(goblin->shout_radius(32.0f) == doctest::Approx(32.0f));

    // The second mob binds a profile of its own, and the profile is a pursuer and nothing
    // else: it takes the player it can see at its aggro range and walks at it, with no stroll
    // and no loot to pick up, and it does not run or call for help. Its numbers are
    // data/mobs.json's, not the profile's.
    const BehaviorProfile* zombie = BehaviorRegistry::get_instance().for_mob("zombie");
    CHECK(zombie != nullptr);
    if (zombie != nullptr) {
        CHECK(zombie->name == "zombie_pursuer");
        CHECK(zombie->disposition == Disposition::Hostile);
        CHECK(zombie->movement == Movement::Ground);
        CHECK(zombie->group == Grouping::Solo);
        CHECK(has_activity(zombie->activity, Activity::Pursuit));
        CHECK_FALSE(has_activity(zombie->activity, Activity::Ambient));
        CHECK_FALSE(has_activity(zombie->activity, Activity::Loot));
        CHECK(zombie->retaliate);
        CHECK(zombie->hunts);
        CHECK_FALSE(zombie->call_for_help);
        CHECK_FALSE(zombie->flee);
        CHECK(zombie->aggro_range == doctest::Approx(35.0f));
    }

    // The other profiles are the combinations the axes are for: each states one
    // disposition and nothing that contradicts it.
    const BehaviorProfile* wolf = BehaviorRegistry::get_instance().find("wolf_pack");
    CHECK(wolf != nullptr);
    if (wolf != nullptr) {
        CHECK(wolf->disposition == Disposition::ConditionalHostile);
        CHECK(wolf->suppressed_by != 0);
        CHECK(wolf->flee_form == kFleeFraction);
        CHECK(wolf->flee_threshold(20.0f) == doctest::Approx(4.0f));  // a fifth
    }
    const BehaviorProfile* deer = BehaviorRegistry::get_instance().find("deer_herd");
    CHECK(deer != nullptr);
    if (deer != nullptr) {
        CHECK(deer->disposition == Disposition::Passive);
        CHECK_FALSE(deer->retaliate);
        CHECK_FALSE(deer->pursues());
        CHECK(deer->lingers());
    }
    const BehaviorProfile* guard = BehaviorRegistry::get_instance().find("guard_post");
    CHECK(guard != nullptr);
    if (guard != nullptr) {
        CHECK(guard->territory == Territory::GuardPost);
        CHECK(guard->territory_radius() == doctest::Approx(8.0f));
    }
    const BehaviorProfile* bat = BehaviorRegistry::get_instance().find("bat_swarm");
    CHECK(bat != nullptr);
    if (bat != nullptr) {
        CHECK(bat->movement == Movement::Flying);
        CHECK(bat->group == Grouping::Swarm);
        // Flying is a GROUND RULE this engine does not apply yet, not a body that cannot
        // move: `moves()` is true for it, and false only for a stationary one.
        CHECK(bat->moves());
    }
}
