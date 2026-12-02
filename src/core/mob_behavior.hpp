#ifndef FARLANDS_MOB_BEHAVIOR_HPP
#define FARLANDS_MOB_BEHAVIOR_HPP

// -----------------------------------------------------------------------------
// What a mob DOES, as data: orthogonal axes, not one behaviour enum.
//
// "behavior_type": "wolf" is the shape this avoids. A wolf is not one of a list of
// mobs; it is conditional-hostile, on the ground, in a pack, retaliatory, and it
// flees when badly hurt -- each of those is an axis, each is shared with mobs it has
// nothing else in common with, and the second mob is a new combination rather than a
// new class. The axes here are:
//
//   disposition  passive, neutral, conditional hostile, hostile
//   movement     ground, flying, swimming, stationary
//   group        solo, pack, herd, swarm
//   reactions    retaliate, flee (and at what health), call for help, feed/tame
//   hunting      hunts (takes the player on sight, inside aggro_range, without a hit)
//   territory    none, home radius, guard post
//   activity     ambient, pursuer, looter (a mask: a body may be several)
//   needs        hunger, feeding, taming, ownership -- what suppressed_by names
//
// `BehaviorProfile` is one resolved combination: every number a decision needs, with
// every field defaulted to the goblin's own numbers, so a profile that states only
// `"disposition": "conditional_hostile"` is a wolf-shaped goblin rather than a mob
// with no numbers. `data/behaviors.json` states them.
//
// The policy (`BehaviorPolicy::decide`) is a pure function of a profile and one
// body's state: no world, no scene, no RNG and no per-mob branch. That is what
// makes it testable in the test binary and repeatable in a probe, and it is why the
// hot path has no if-chain over mob names -- a body's behaviour is the profile it
// carries.
//
// Godot-free, like `mob_attributes`: the file read and the Dictionary translation
// live in the `MobBehaviors` binding.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/mob_attributes.hpp"

namespace VoxelEngine {

// --- The axes -----------------------------------------------------------------
enum class Disposition : uint8_t {
    Passive = 0,          // never acquires anything, even when hit
    Neutral,              // ignores everything until it is provoked
    ConditionalHostile,   // hostile unless a needs flag suppresses it
    Hostile,              // always
};

enum class Movement : uint8_t { Ground = 0, Flying, Swimming, Stationary };

enum class Grouping : uint8_t { Solo = 0, Pack, Herd, Swarm };

enum class Territory : uint8_t { None = 0, HomeRadius, GuardPost };

// What this tick is decided to be: five modes for every mob, and the machinery
// behind each is the body's (the planner walks a pursuit, the swim carries a
// chase through water, and the loot errand is the body's own).
enum class BehaviorMode : uint8_t { Idle = 0, Pursue, Fight, Flee, Home };

// `activity` is a MASK, not a choice: a body may be ambient and a pursuer and a
// looter at once, and a zombie is a pursuer with neither of the other two.
enum class Activity : uint8_t {
    Ambient = 1u << 0,
    Pursuit = 1u << 1,
    Loot = 1u << 2,
};

inline constexpr uint8_t kAllActivity = static_cast<uint8_t>(Activity::Ambient) |
                                       static_cast<uint8_t>(Activity::Pursuit) |
                                       static_cast<uint8_t>(Activity::Loot);

// What a body is that turns a conditional hostile off: "fed" by a player, "tamed".
enum class Suppressor : uint8_t {
    Fed = 1u << 0,
    Tamed = 1u << 1,
};

inline constexpr bool has_activity(uint8_t mask, Activity what) noexcept {
    return (mask & static_cast<uint8_t>(what)) != 0;
}

// Which of the two run-away thresholds a file stated: half-hearts, or a share
// of the body's own bar. Two answers to one question are refused rather than
// one silently winning, so the form is what the parse records.
inline constexpr uint8_t kFleeAbsolute = 1;   // `reactions.flee.health`, half-hearts
inline constexpr uint8_t kFleeFraction = 2;   // `reactions.flee.health_fraction`, 0 to 1

// --- One resolved combination -------------------------------------------------
struct BehaviorProfile {
    std::string name;

    Disposition disposition = Disposition::Hostile;
    Movement movement = Movement::Ground;
    Grouping group = Grouping::Pack;
    Territory territory = Territory::None;
    uint8_t activity = kAllActivity;  // ambient + pursuer + looter
    uint8_t suppressed_by = 0;        // Suppressor bits: what turns hostility off

    // Reactions. `flee` off is a body that fights to the end.
    bool retaliate = true;
    // Whether it gives itself a target: takes the player on sight, inside `aggro_range`, without
    // waiting to be hit. It is the ACQUISITION half -- `disposition` answers whether it may fight
    // once it has one -- and it is refused on a passive or neutral body, where a target only ever
    // comes from a hit or a shout.
    bool hunts = false;
    bool flee = true;
    // The threshold: `flee_health` is the absolute one the goblin uses, and
    // `flee_fraction` is a share of the body's own max health for a mob whose bar
    // is not a goblin's. At most one of them is stated, and `flee_form` is which
    // (0 means neither, which is the goblin's absolute default).
    float flee_health = 4.0f;
    float flee_fraction = 0.0f;
    uint8_t flee_form = 0;
    float flee_distance = 16.0f;  // blocks: how far a run-away goes before it ends
    float flee_radius = 8.0f;     // blocks: how far a sprint of the run-away aims
    bool call_for_help = true;
    float call_radius = 0.0f;     // blocks; 0 = the body's own alert_box
    bool tame = false;             // may be tamed (a feeding rule, not a fight one)

    // Territory. A radius of zero is refused when the axis names one.
    float home_radius = 0.0f;
    float guard_radius = 0.0f;

    // The fight's own shape.
    float reach = 1.45f;        // blocks: where a blow lands
    float reach_slack = 0.5f;   // ...kept while it is already inside, so it does not flicker
    float stop_distance = 0.9f; // inside this it stops walking and swings
    float close_gap = 4.0f;     // with no route, it walks the last pace in this range
    float press_rise = 0.5f;    // ...and only at a target no higher than this
    float aggro_range = 16.0f;  // blocks: a hit past this is not a fight it takes
    float leash = 0.0f;         // blocks; 0 = the body's own follow_range

    // Whether this body MOVES at all. A stationary body's caller makes no wish for
    // it; ground, flying and swimming all move -- a flying body has no ground rule
    // in this engine yet, which is the axis the next mob needs, not a reason to
    // freeze it. (`walks` used to answer this and meant "is on the ground", so a
    // flying body read as one that could not move.)
    [[nodiscard]] bool moves() const noexcept { return movement != Movement::Stationary; }
    [[nodiscard]] bool lingers() const noexcept {
        return has_activity(activity, Activity::Ambient);
    }
    [[nodiscard]] bool pursues() const noexcept {
        return has_activity(activity, Activity::Pursuit);
    }
    [[nodiscard]] bool loots() const noexcept {
        return has_activity(activity, Activity::Loot);
    }
    // The half-hearts it runs at: the absolute number, or the share of this
    // body's own bar.
    [[nodiscard]] float flee_threshold(float max_health) const noexcept {
        if (flee_form == kFleeFraction) {
            return flee_fraction * (max_health > 0.0f ? max_health : 1.0f);
        }
        return flee_health;
    }
    // The blocks it may be lured from its target.
    [[nodiscard]] float leash_distance(float follow_range) const noexcept {
        return leash > 0.0f ? leash : follow_range;
    }
    // The blocks its shout carries.
    [[nodiscard]] float shout_radius(float alert_box) const noexcept {
        return call_radius > 0.0f ? call_radius : alert_box;
    }
    [[nodiscard]] float territory_radius() const noexcept {
        return territory == Territory::GuardPost ? guard_radius : home_radius;
    }
};

// One mob name and the profile it runs.
struct MobBehaviorBinding {
    std::string mob;      // "goblin"
    std::string profile;  // "goblin_pack"
};

// What the two documents resolve to: the profiles from `data/behaviors.json`, and
// the bodies' own assignments, read from `data/mobs.json`.
struct BehaviorSet {
    std::vector<BehaviorProfile> profiles;
    std::vector<MobBehaviorBinding> mobs;

    [[nodiscard]] const BehaviorProfile* profile(const std::string& name) const noexcept;
    // The profile a mob runs: its own `behavior` binding's, then a profile named
    // after it, or nullptr (its caller keeps the built-in defaults).
    [[nodiscard]] const BehaviorProfile* for_mob(const std::string& mob) const noexcept;
    [[nodiscard]] size_t profile_count() const noexcept { return profiles.size(); }
    [[nodiscard]] size_t mob_count() const noexcept { return mobs.size(); }
};

// The active set. It is never empty: the registry starts with the built-in
// `goblin` profile, so a build with no file is a goblin, not a body with no
// behaviour.
class BehaviorRegistry {
public:
    static BehaviorRegistry& get_instance();

    [[nodiscard]] const BehaviorSet& active() const noexcept { return active_; }
    [[nodiscard]] const BehaviorProfile* for_mob(const std::string& mob) const noexcept {
        return active_.for_mob(mob);
    }
    [[nodiscard]] const BehaviorProfile* find(const std::string& name) const noexcept {
        return active_.profile(name);
    }

    // Parses and validates a whole {"profiles": {...}} document into `out`
    // WITHOUT touching the active set, so a load of two files can be
    // all-or-nothing. `error` names the field and the reason.
    [[nodiscard]] bool stage(const std::string& text, BehaviorSet& out,
                             std::string* error = nullptr) const;

    // Replaces the active set. The only call that changes what a body reads; a
    // body copies its profile once, at spawn, so a reload reaches the next body
    // rather than one mid-fight.
    void commit(BehaviorSet&& next) noexcept;
    // Puts the built-in set back (a test, a probe).
    void reset_to_builtin() noexcept;

private:
    BehaviorSet active_;
};

// --- One body's state, and the policy's answer --------------------------------
// Everything here is a number or a flag the caller already knows. Nothing asks the
// world a question: the caller does that (a line of sight, a liquid cell, a route)
// and hands the answer in, which is what keeps the policy pure.
struct BehaviorState {
    float health = 0.0f;
    float max_health = 0.0f;
    float follow_range = 0.0f;  // the body's own, from data/mobs.json

    bool has_target = false;
    bool target_dead = false;
    bool sees = false;   // a line of sight to the target
    bool wet = false;    // this body is in liquid, or the target is
    bool has_route = false;

    float gap = 0.0f;  // 3D distance to the target
    float away = 0.0f; // flat distance, for the run-away
    float dy = 0.0f;   // target's feet minus this body's feet
    float home_distance = 0.0f;  // flat distance from its home, when it has one
    bool has_home = false;

    bool was_in_reach = false;  // last tick's answer, for the reach's slack
    int32_t anger_ticks = 0;
    bool provoked = false;     // hit or alerted this tick
    uint8_t suppressors = 0;   // Suppressor bits this body currently satisfies
};

// The three ambient verbs, and nothing else: they are the profile's, not a tick's,
// and they are all a body's idle clock needs. A whole `BehaviorDecision` would
// carry ten more fields the caller never reads, built every tick for two bools.
struct BehaviorAmbient {
    bool wander = true;   // may roll a stroll
    bool loot = true;     // may take a loot errand
    bool shout = false;   // a hit wakes the pack (needs a pack to reach)
};
// Three bools, and it says so in a way that holds wherever `bool` is one byte: the
// contract is that an idle tick pays for three flags, not for a decision.
static_assert(sizeof(BehaviorAmbient) == 3 * sizeof(bool),
              "the ambient answer is three bools and nothing else");

struct BehaviorDecision {
    BehaviorMode mode = BehaviorMode::Idle;

    bool may_target = true;    // false: this body ignores everything
    bool suppressed = false;   // a needs flag turned its hostility off
    bool give_up = false;      // the fight is over (dead, anger out, past the leash)
    bool flee = false;         // run away
    bool in_reach = false;     // close enough to swing, slack included
    bool press = false;        // walk the last pace straight at the target
    bool home = false;         // territory: walk home instead of the target
    // The idle half, in ONE place: the same struct the body's own clock asks for,
    // so its defaults and the decision's cannot disagree.
    BehaviorAmbient ambient{};
    float leash = 0.0f;        // the distance the fight is ended past
    float flee_at = 0.0f;      // the half-hearts it runs at
};

class BehaviorPolicy {
public:
    // The one decision function. Every branch reads a flag or a threshold out of
    // `profile`; none reads the mob's name, so a new mob is a new combination
    // rather than a new branch.
    [[nodiscard]] static BehaviorDecision decide(const BehaviorProfile& profile,
                                                 const BehaviorState& state) noexcept;

    // The three ambient verbs (stroll, loot, shout), which are the profile's and
    // not this tick's: a body asks for them when it is about to roll a stroll,
    // scan for a pile or shout for its pack, and `decide` starts from the same
    // call. One owner for "may this body do it at all", and no second copy of
    // the rule in the body.
    [[nodiscard]] static BehaviorAmbient idle(const BehaviorProfile& profile) noexcept;
};

// --- The files ----------------------------------------------------------------
// Parses a whole {"profiles": {...}} document into `out`: every profile, every
// nested group, validated as it goes, so `out` is only ever a set of profiles
// that could run. The bindings are the mobs' own and are read from
// `data/mobs.json` (`behavior_detail::read_mob_bindings`). `error` names the
// field and the reason.
[[nodiscard]] bool parse_behaviors_json(const std::string& text, BehaviorSet& out,
                                        std::string* error = nullptr);

// The pair, all or nothing: stages BOTH documents, resolves every mob's
// `behavior` against the profiles, and commits only if all of it parsed and
// validated. On any failure the active mobs and behaviours stay exactly
// as they were, and `error` says which file denied it. An EMPTY behaviours text is
// the built-in set, not a failure: a build with no behaviours file is a goblin.
[[nodiscard]] bool load_mob_config(const std::string& mobs_text,
                                   const std::string& behaviors_text,
                                   std::string* error = nullptr);

} // namespace VoxelEngine

#endif // FARLANDS_MOB_BEHAVIOR_HPP
