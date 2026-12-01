#ifndef FARLANDS_GODOT_BINDINGS_MOB_BEHAVIORS_HPP
#define FARLANDS_GODOT_BINDINGS_MOB_BEHAVIORS_HPP

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>

// The behaviour file, for GDScript: the pair's load, one profile as a
// Dictionary, and the policy's own decision on a state the caller hands in.
//
// Static methods only, like `Mobs` and `LootTables`, so a script calls the class
// and nothing is instantiated. The parsing, the validation, the overrides and the
// decision are all in `src/core/mob_behavior*`; this is the file read and the
// struct <-> Dictionary translation, because those are the parts that need Godot.
//
// `decide` is the one method a probe drives without a world: it answers what a
// body with that state would do, from the profile's own numbers, so the six
// behaviour cases are checked in one headless script.
class MobBehaviors : public godot::RefCounted {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) - GDCLASS generates operator=
    GDCLASS(MobBehaviors, godot::RefCounted)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // Reads BOTH files, all or nothing: the mobs (attributes and each entry's own
    // `behavior`) and the behaviour profiles, staged and then committed together. False (with `last_error`)
    // leaves the previous configuration exactly as it was, and an absent
    // behaviours file is the built-in set rather than a failure.
    static bool load(const godot::String& mobs_path, const godot::String& behaviors_path);

    // Why the last `load` failed, or an empty String.
    static godot::String last_error();
    // How many loads succeeded, which is what a probe checks a failed load against.
    static int64_t reloads();
    // Puts the built-in set back: the goblin's own numbers, and nothing else.
    static void reset_to_builtin();

    // Every profile name, and every mob `data/mobs.json` binds to one.
    static godot::Array profile_names();
    static godot::Array mob_names();
    // One profile as a Dictionary: the axes, every threshold, and the two nested
    // groups. An empty Dictionary when no profile has that name.
    static godot::Dictionary profile(const godot::String& name);
    // The profile a mob runs, resolved: its binding's, the profile named after
    // it, or an empty Dictionary.
    static godot::Dictionary for_mob(const godot::String& mob);
    // Every mob `data/mobs.json` describes that the pair gives NO profile at all:
    // no `behavior` and no profile named after it, so it runs the built-in goblin.
    // `load` warns for each one, and a probe reads it to prove the warning's branch
    // was taken rather than trusting a message it cannot capture.
    static godot::PackedStringArray unprofiled_names();

    // The policy's answer for one state: `mode`, `may_target`, `suppressed`,
    // `give_up`, `flee`, `in_reach`, `press`, `wander`, `loot`, `home`,
    // `shout`, `leash` and `flee_at`. The state's keys are `health`,
    // `max_health`, `follow_range`, `has_target`, `target_dead`, `sees`, `wet`,
    // `has_route`, `gap`, `away`, `dy`, `home_distance`, `has_home`,
    // `was_in_reach`, `anger_ticks`, `provoked`, `fed` and `tamed`; a key that
    // is absent is zero and a false flag.
    static godot::Dictionary decide(const godot::String& profile,
                                     const godot::Dictionary& state);

protected:
    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_MOB_BEHAVIORS_HPP
