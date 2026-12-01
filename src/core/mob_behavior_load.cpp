#include "core/mob_behavior.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/mob_behavior_internal.hpp"

// The registry, the pair's transaction, and the lookups.
//
// The load is all or nothing in the order the two files are read: the mobs'
// numbers are staged, the behaviours are staged (parsed, resolved and
// validated), every binding is checked against the mobs that were staged, and
// only then are both committed. An assignment of two vectors cannot throw, so
// there is no window in which a body sees one file's numbers beside the other
// file's absence -- which is exactly the half-updated state a load order of
// commit-as-you-go produces.

namespace VoxelEngine {

const BehaviorProfile* BehaviorSet::profile(const std::string& name) const noexcept {
    for (const BehaviorProfile& profile : profiles) {
        if (profile.name == name) return &profile;
    }
    return nullptr;
}

const BehaviorProfile* BehaviorSet::for_mob(const std::string& mob) const noexcept {
    for (const MobBehaviorBinding& binding : mobs) {
        if (binding.mob != mob) continue;
        const BehaviorProfile* found = profile(binding.profile);
        if (found != nullptr) return found;
    }
    // A mob with no binding runs the profile named after it, which is what makes
    // `{"profiles": {"deer": {...}}}` a mob without a second map.
    return profile(mob);
}

BehaviorRegistry& BehaviorRegistry::get_instance() {
    // A function-local static, built on first use: the set holds strings and
    // vectors, so it is not something a compiler can place at load time.
    static BehaviorRegistry registry = [] {
        BehaviorRegistry first;
        first.commit(behavior_detail::builtin_set());
        return first;
    }();
    return registry;
}

bool BehaviorRegistry::stage(const std::string& text, BehaviorSet& out,
                             std::string* error) const {
    if (text.empty()) {
        // An absent file is the built-in set, not a failure: a build with no
        // behaviours.json is a goblin.
        out = behavior_detail::builtin_set();
        return true;
    }
    return parse_behaviors_json(text, out, error);
}

void BehaviorRegistry::commit(BehaviorSet&& next) noexcept {
    // A set with no profiles is a registry nothing can be asked, and
    // `for_mob` answering nullptr everywhere would be a mob with no behaviour.
    // The caller has already validated; this is only the base case.
    if (next.profile_count() == 0) return;
    active_ = std::move(next);
}

void BehaviorRegistry::reset_to_builtin() noexcept {
    active_ = behavior_detail::builtin_set();
}

bool load_mob_config(const std::string& mobs_text, const std::string& behaviors_text,
                     std::string* error) {
    // 1. Stage the attributes. Nothing is active yet.
    std::vector<MobAttributes> mobs;
    if (!parse_mobs_json(mobs_text, mobs, error)) return false;

    // 2. Stage the behaviours: parsed, every override resolved, every profile
    //    validated. A malformed file stops here, with the field named.
    BehaviorSet behaviors;
    if (!BehaviorRegistry::get_instance().stage(behaviors_text, behaviors, error)) return false;

    // 3. Every binding names a mob `data/mobs.json` describes. A behaviour for
    //    a body nobody describes is a reference to nothing, and it is the check
    //    that only the pair can make.
    for (const MobBehaviorBinding& binding : behaviors.mobs) {
        bool found = false;
        for (const MobAttributes& mob : mobs) {
            if (mob.name == binding.mob) {
                found = true;
                break;
            }
        }
        if (found) continue;
        if (error != nullptr) {
            *error = "mob \"" + binding.mob + "\": behaviour \"" + binding.profile +
                     "\" names a mob data/mobs.json does not describe";
        }
        return false;
    }

    // 4. Both at once, in the only order that leaves no body half-updated.
    MobRegistry::get_instance().commit(std::move(mobs));
    BehaviorRegistry::get_instance().commit(std::move(behaviors));
    return true;
}

} // namespace VoxelEngine
