#include "doctest.h"

#include "core/mob_attributes.hpp"

#include <fstream>
#include <sstream>
#include <string>

using namespace VoxelEngine;

namespace {

// The shipped file, read the way the startup load reads it: the parse is what is under
// test, not the file open, so this is the only place a path appears.
std::string read_data_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return {};
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// A file written the way data/mobs.json writes one: a full entry, a partial one (the fields
// it leaves out keep their defaults), and a `_comment` beside both.
const char* kMobs = R"({
  "_comment": "not a mob",
  "mobs": {
    "_comment": "not a mob either",
    "goblin": { "health": 12, "damage": 2, "speed": 0.30,
                "follow_range": 35, "alert_box": 32, "anger_window": [400, 799],
                "height": 1.3, "step_height": 0.6, "safe_fall_distance": 3.0,
                "fall_damage_multiplier": 1.0, "armor": 0.0,
                "knockback_resistance": 0.0,
                "offhand_item": "torch", "offhand_chance": 0.25 },
    "skeleton": { "health": 20, "speed": 0.25 }
  }
})";

} // namespace

TEST_CASE("mob attributes read every field, and default what a file leaves out") {
    MobRegistry& registry = MobRegistry::get_instance();
    std::string error;
    CHECK(registry.load_from_json(kMobs, &error));
    CHECK(error.empty());
    CHECK(registry.mob_count() == 2);

    const MobAttributes* goblin = registry.find("goblin");
    CHECK(goblin != nullptr);
    if (goblin != nullptr) {
        CHECK(goblin->name == "goblin");
        CHECK(goblin->health == doctest::Approx(12.0f));
        CHECK(goblin->damage == doctest::Approx(2.0f));
        CHECK(goblin->speed == doctest::Approx(0.30f));
        CHECK(goblin->follow_range == doctest::Approx(35.0f));
        CHECK(goblin->alert_box == doctest::Approx(32.0f));
        CHECK(goblin->height == doctest::Approx(1.3f));
        CHECK(goblin->anger_min_ticks == 400);
        CHECK(goblin->anger_max_ticks == 799);
        CHECK(goblin->step_height == doctest::Approx(0.6f));
        CHECK(goblin->safe_fall_distance == doctest::Approx(3.0f));
        CHECK(goblin->fall_damage_multiplier == doctest::Approx(1.0f));
        CHECK(goblin->armor == doctest::Approx(0.0f));
        CHECK(goblin->knockback_resistance == doctest::Approx(0.0f));
        CHECK(goblin->offhand_item == "torch");
        CHECK(goblin->offhand_chance == doctest::Approx(0.25f));
    }

    // A partial entry is a mob that changed what it had to: the rest is the struct's own
    // default, which is what makes a new entry two lines instead of seven.
    const MobAttributes* skeleton = registry.find("skeleton");
    CHECK(skeleton != nullptr);
    if (skeleton != nullptr) {
        CHECK(skeleton->health == doctest::Approx(20.0f));
        CHECK(skeleton->speed == doctest::Approx(0.25f));
        CHECK(skeleton->damage == doctest::Approx(MobAttributes{}.damage));
        CHECK(skeleton->follow_range == doctest::Approx(MobAttributes{}.follow_range));
        CHECK(skeleton->alert_box == doctest::Approx(MobAttributes{}.alert_box));
        CHECK(skeleton->anger_min_ticks == MobAttributes{}.anger_min_ticks);
        CHECK(skeleton->anger_max_ticks == MobAttributes{}.anger_max_ticks);
        CHECK(skeleton->step_height == doctest::Approx(MobAttributes{}.step_height));
        CHECK(skeleton->safe_fall_distance == doctest::Approx(MobAttributes{}.safe_fall_distance));
        CHECK(skeleton->fall_damage_multiplier ==
              doctest::Approx(MobAttributes{}.fall_damage_multiplier));
        CHECK(skeleton->armor == doctest::Approx(MobAttributes{}.armor));
        CHECK(skeleton->knockback_resistance ==
              doctest::Approx(MobAttributes{}.knockback_resistance));
        // An entry that names no offhand is empty-handed: the torch is the goblin's, not
        // every body's inheritance.
        CHECK(skeleton->offhand_item.empty());
        CHECK(skeleton->offhand_chance == doctest::Approx(0.0f));
    }

    // The defaults are the plain, unarmoured mob's own numbers, so an entry
    // that states none of the five behaves exactly as a body with no entry did
    // before the fields existed.
    CHECK(MobAttributes{}.step_height == doctest::Approx(0.6f));
    // A mob that states no height is solved as a player is, which is the 1.8 box.
    CHECK(MobAttributes{}.height == doctest::Approx(1.8f));
    CHECK(MobAttributes{}.safe_fall_distance == doctest::Approx(3.0f));
    CHECK(MobAttributes{}.fall_damage_multiplier == doctest::Approx(1.0f));
    CHECK(MobAttributes{}.armor == doctest::Approx(0.0f));
    CHECK(MobAttributes{}.knockback_resistance == doctest::Approx(0.0f));
    CHECK(MobAttributes{}.offhand_item.empty());
    CHECK(MobAttributes{}.offhand_chance == doctest::Approx(0.0f));

    // A comment key is not a mob, and an unknown name is nothing at all: the walker's own
    // constants are the fallback, so a typo here must not invent a body.
    CHECK(registry.find("_comment") == nullptr);
    CHECK(registry.find("dragon") == nullptr);
}

TEST_CASE("a mob entry that cannot be a body is refused, naming the field") {
    MobRegistry& registry = MobRegistry::get_instance();
    std::string error;
    CHECK(registry.load_from_json(kMobs, &error));

    // Each of these parses as JSON and describes something that is not a mob. The error has
    // to name the field, because a data file is edited by hand and "mobs.json is bad" is not
    // an answer.
    auto refuses = [&](const char* text, const char* field) {
        std::string why;
        const bool loaded = registry.load_from_json(text, &why);
        CHECK_FALSE(loaded);
        CHECK(why.find(field) != std::string::npos);
        // ...and the goblin it loaded before is still a goblin: a broken edit is a mistake to
        // fix, not a reason for every body in the game to lose its numbers.
        const MobAttributes* goblin = registry.find("goblin");
        CHECK(goblin != nullptr);
        if (goblin != nullptr) CHECK(goblin->health == doctest::Approx(12.0f));
    };

    refuses(R"({"mobs": {"ghost": {"health": 0}}})", "health");
    refuses(R"({"mobs": {"ghost": {"damage": -1}}})", "damage");
    refuses(R"({"mobs": {"ghost": {"speed": 0}}})", "speed");
    refuses(R"({"mobs": {"ghost": {"follow_range": 0}}})", "follow_range");
    refuses(R"({"mobs": {"ghost": {"alert_box": -2}}})", "alert_box");
    refuses(R"({"mobs": {"ghost": {"height": 0}}})", "height");
    refuses(R"({"mobs": {"ghost": {"anger_window": [900, 400]}}})", "anger_window");
    refuses(R"({"mobs": {"ghost": {"anger_window": "soon"}}})", "anger_window");
    refuses(R"({"mobs": {"ghost": {"step_height": -0.1}}})", "step_height");
    refuses(R"({"mobs": {"ghost": {"safe_fall_distance": -1}}})", "safe_fall_distance");
    refuses(R"({"mobs": {"ghost": {"fall_damage_multiplier": -2}}})",
            "fall_damage_multiplier");
    refuses(R"({"mobs": {"ghost": {"armor": -1}}})", "armor");
    refuses(R"({"mobs": {"ghost": {"knockback_resistance": 1.5}}})",
            "knockback_resistance");
    refuses(R"({"mobs": {"ghost": {"knockback_resistance": -0.5}}})",
            "knockback_resistance");
    refuses(R"({"mobs": {"ghost": {"offhand_chance": 2}}})", "offhand_chance");
    refuses(R"({"mobs": {"ghost": {"offhand_chance": -0.1}}})", "offhand_chance");
    refuses(R"({"mobs": {"ghost": {"offhand_chance": 0.5}}})", "offhand_item");
    refuses(R"({"mobs": {"ghost": {"offhand_item": 4}}})", "offhand_item");
    refuses(R"({"mobs": {"ghost": {"armor": "plate"}}})", "armor");
    refuses(R"({"mobs": {"ghost": {"health": "lots"}}})", "health");
    refuses(R"({"mobs": []})", "mobs");
    refuses(R"({"tables": {}})", "mobs");
    refuses("not json", "JSON");
}

TEST_CASE("the shipped data/mobs.json describes the mobs the game spawns") {
    // The file is the contract: these are the numbers the mobs were tuned to —
    // health 12, the attack damage, the wander speed, the chase leash, the alert
    // radius, the anger-window pair and the body height — and the zombie and
    // skeleton are entries with no walker constants behind them at all. Tuning one
    // is a diff here, and this test is what makes the diff a
    // deliberate one rather than a silent behaviour change.
    const std::string text = read_data_file("data/mobs.json");
    CHECK_FALSE(text.empty());
    std::string error;
    MobRegistry& registry = MobRegistry::get_instance();
    CHECK(registry.load_from_json(text, &error));
    CHECK(error.empty());

    const MobAttributes* goblin = registry.find("goblin");
    CHECK(goblin != nullptr);
    if (goblin == nullptr) return;
    CHECK(goblin->health == doctest::Approx(12.0f));         // six hearts
    CHECK(goblin->damage == doctest::Approx(2.0f));          // one half-heart a blow
    CHECK(goblin->height == doctest::Approx(1.4375f));       // its model's own top: 23 pixels
    CHECK(goblin->speed == doctest::Approx(0.30f));          // a spider's pace
    CHECK(goblin->follow_range == doctest::Approx(35.0f));   // a zombie's follow range
    CHECK(goblin->alert_box == doctest::Approx(32.0f));      // a pigman's shout
    CHECK(goblin->anger_min_ticks == 400);                   // twenty seconds...
    CHECK(goblin->anger_max_ticks == 799);                   // ...to forty
    CHECK(goblin->step_height == doctest::Approx(0.6f));     // a slab, not a block
    CHECK(goblin->safe_fall_distance == doctest::Approx(3.0f));     // the plan's own drop
    CHECK(goblin->fall_damage_multiplier == doctest::Approx(1.0f));  // price as written
    CHECK(goblin->armor == doctest::Approx(0.0f));           // a bare goblin
    CHECK(goblin->knockback_resistance == doctest::Approx(0.0f));

    // The other mobs are data entries and nothing else: ten hearts, a heavier blow, a
    // taller body and a slower walk than the goblin, all read off the same table.
    CHECK(registry.mob_count() == 3);
    const MobAttributes* zombie = registry.find("zombie");
    CHECK(zombie != nullptr);
    if (zombie == nullptr) return;
    CHECK(zombie->name == "zombie");
    CHECK(zombie->health == doctest::Approx(20.0f));       // ten hearts
    CHECK(zombie->damage == doctest::Approx(3.0f));        // a harder hit than the goblin's
    CHECK(zombie->height == doctest::Approx(2.0f));        // the model's own top
    CHECK(zombie->speed == doctest::Approx(0.23f));        // slower than the goblin's 0.30
    CHECK(zombie->follow_range == doctest::Approx(35.0f));
    CHECK(zombie->alert_box == doctest::Approx(35.0f));
    CHECK(zombie->anger_min_ticks == 400);
    CHECK(zombie->anger_max_ticks == 799);
    CHECK(zombie->step_height == doctest::Approx(0.6f));
    CHECK(zombie->safe_fall_distance == doctest::Approx(3.0f));
    CHECK(zombie->fall_damage_multiplier == doctest::Approx(1.0f));
    CHECK(zombie->armor == doctest::Approx(0.0f));
    CHECK(zombie->knockback_resistance == doctest::Approx(0.0f));

    // The skeleton shares the zombie's frame -- same bar, same pace, same window -- with a
    // lighter blow and its model's own top, a touch under two blocks.
    const MobAttributes* skeleton = registry.find("skeleton");
    CHECK(skeleton != nullptr);
    if (skeleton == nullptr) return;
    CHECK(skeleton->name == "skeleton");
    CHECK(skeleton->health == doctest::Approx(20.0f));
    CHECK(skeleton->damage == doctest::Approx(2.0f));
    CHECK(skeleton->height == doctest::Approx(1.90625f));
    CHECK(skeleton->speed == doctest::Approx(0.23f));
    CHECK(skeleton->follow_range == doctest::Approx(35.0f));
    CHECK(skeleton->alert_box == doctest::Approx(35.0f));
    CHECK(skeleton->anger_min_ticks == 400);
    CHECK(skeleton->anger_max_ticks == 799);
    CHECK(skeleton->step_height == doctest::Approx(0.6f));
    CHECK(skeleton->safe_fall_distance == doctest::Approx(3.0f));
    CHECK(skeleton->fall_damage_multiplier == doctest::Approx(1.0f));
    CHECK(skeleton->armor == doctest::Approx(0.0f));
    CHECK(skeleton->knockback_resistance == doctest::Approx(0.0f));

    // Equipment is a mob's own too: the goblin's quarter-chance torch is its entry's, and the
    // zombie's and skeleton's entries name none, so they spawn empty-handed and their tables
    // are their whole drops. Only the goblin kicks.
    CHECK(goblin->offhand_item == "torch");
    CHECK(goblin->offhand_chance == doctest::Approx(0.25f));
    CHECK(goblin->kicks);
    CHECK(zombie->offhand_item.empty());
    CHECK(zombie->offhand_chance == doctest::Approx(0.0f));
    CHECK_FALSE(zombie->kicks);
    CHECK(skeleton->offhand_item.empty());
    CHECK(skeleton->offhand_chance == doctest::Approx(0.0f));
    CHECK_FALSE(skeleton->kicks);
}
