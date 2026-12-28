// V1's mob SIMULATION: see mob_sim.hpp. The data is the mob and behaviour tables, the
// movement is the shared steering code, the pace is the profile's rule; the models and poses
// are `MobDraw`'s (`src/client/mobs/vk_mob_draw.hpp`).

#include "engine/mobs/mob_sim.hpp"

#include "engine/mobs/mob_files.hpp"

#include "core/mob_equipment.hpp"
#include "core/mob_loot.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/loot_table.hpp"
#include "core/mob_behavior.hpp"
#include "core/mob_jump.hpp"
#include "core/mob_pace.hpp"
#include "core/mob_stroll.hpp"
#include "core/mob_swim.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/player_damage.hpp"
#include "engine/item_drops.hpp"
#include "engine/mobs/mob_target.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace VoxelEngine {
namespace {

using mob_files::read_text;

} // namespace

bool MobSim::load() {
    if (loaded_) return true;
    // The kit's names are items: `data/items.json` through `ItemRegistry`, so
    // `torch` resolves to the item mobs carry. The registry APPENDS on every
    // load, so this is guarded the way `ensure_items_loaded`/`ensure_item_table` guard
    // theirs: a second load would double the table and shift every later id.
    if (VoxelEngine::ItemRegistry::get_instance().get_item_count() == 0) {
        const std::string items_text = read_text("data/items.json");
        if (!items_text.empty()) {
            std::string items_error;
            if (!VoxelEngine::ItemRegistry::get_instance().load_from_json(items_text,
                                                                         &items_error)) {
                std::printf("[v1] mob: data/items.json did not load: %s\n",
                            items_error.c_str());
            }
        }
    }
    const std::string mobs_text = read_text("data/mobs.json");
    const std::string behaviors_text = read_text("data/behaviors.json");
    if (mobs_text.empty()) {
        std::printf("[v1] mob: data/mobs.json not found, no body to walk\n");
        std::fflush(stdout);
        return false;
    }
    std::string error;
    if (!VoxelEngine::load_mob_config(mobs_text, behaviors_text, &error)) {
        std::printf("[v1] mob: data/mobs.json and data/behaviors.json did not load: %s\n",
                    error.c_str());
        std::fflush(stdout);
        return false;
    }
    // The loot tables, so a death has something to roll: `data/loot_tables.json` through the
    // `LootRegistry` parser.
    const std::string loot_text = read_text("data/loot_tables.json");
    if (loot_text.empty() ||
        !VoxelEngine::LootRegistry::get_instance().load_from_json(loot_text, &error)) {
        std::printf("[v1] mob: data/loot_tables.json did not load (%s), a death leaves nothing\n",
                    error.c_str());
    }
    loaded_ = true;
    std::printf("[v1] mob: %d mobs, %d behaviour profiles, from the two-file mob and behaviour load\n",
                static_cast<int>(VoxelEngine::MobRegistry::get_instance().mob_count()),
                static_cast<int>(
                    VoxelEngine::BehaviorRegistry::get_instance().active().profile_count()));
    std::fflush(stdout);
    return true;
}


bool MobSim::spawn_at(const std::string& name, const farlands::Vec3& feet) {
    if (!load()) return false;
    const VoxelEngine::MobAttributes* attributes =
        VoxelEngine::MobRegistry::get_instance().find(name);
    if (attributes == nullptr) {
        std::printf("[v1] mob: no entry '%s' in data/mobs.json\n", name.c_str());
        std::fflush(stdout);
        return false;
    }
    auto body = std::make_unique<MobBody>();
    body->uid = static_cast<int32_t>(bodies_.size());
    body->name = name;
    body->attributes = attributes;
    body->spawn = feet;
    body->sim.reset(feet);
    body->facing_target = body->facing;
    // The model is the draw side's to resolve (`MobDraw::draw_parts` asks `model_for` on the
    // first frame the body is posed); the sim places the body whether or not the .obj exists.
    body->model_index = MobBody::kModelUnresolved;
    roll_kit(*body);
    body->fight.health = attributes->health;
    // The mob's own numbers, the same knobs the first body sets: a body that turns up on its own
    // is the body the file describes, not a second kind.
    body->sim.set_body_height(attributes->height);
    body->sim.set_safe_fall_distance(attributes->safe_fall_distance);
    body->sim.set_fall_damage_multiplier(attributes->fall_damage_multiplier);
    body->sim.set_knockback_resistance(attributes->knockback_resistance);
    std::printf("[v1] mob: %s turns up at %.2f,%.2f,%.2f, health %.1f\n", name.c_str(),
                static_cast<double>(feet.x), static_cast<double>(feet.y),
                static_cast<double>(feet.z), static_cast<double>(attributes->health));
    std::fflush(stdout);
    bodies_.push_back(std::move(body));
    return true;
}

farlands::Vec3 MobSim::first_body_feet() const {
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (!body->dead) return body->drawn_position();
    }
    return farlands::Vec3{0.0f, 0.0f, 0.0f};
}

farlands::Vec3 MobSim::body_feet(int32_t index) const {
    int32_t seen = 0;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead) continue;
        if (seen == index) return body->drawn_position();
        ++seen;
    }
    return farlands::Vec3{0.0f, 0.0f, 0.0f};
}

bool MobSim::body_label(int32_t index, const char** name, const char** state) const {
    int32_t seen = 0;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead) continue;
        if (seen == index) {
            if (name != nullptr) *name = body->name.c_str();
            if (state != nullptr) *state = body->state;
            return true;
        }
        ++seen;
    }
    return false;
}

int32_t MobSim::carried_lights(const farlands::Vec3& eye, VoxelEngine::EntityLight* out,
                               int32_t capacity) const {
    if (out == nullptr || capacity <= 0) return 0;
    // Nearest first: the shader's array is the four closest, so a crowd's far torches fall off
    // rather than the near ones.
    struct Found {
        VoxelEngine::EntityLight light;
        float distance = 0.0f;
    };
    Found found[VoxelEngine::kMaxEntityLights];
    int32_t count = 0;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead || body->offhand <= 0) continue;
        const farlands::Vec3 at = body->sim.get_position();
        Found candidate;
        candidate.light = VoxelEngine::pack_entity_light(at.x, at.y + 1.0f, at.z, 14, 1.0f, 0.86f,
                                                         0.55f);
        const float dx = at.x - eye.x;
        const float dy = at.y + 1.0f - eye.y;
        const float dz = at.z - eye.z;
        candidate.distance = dx * dx + dy * dy + dz * dz;
        // Insert in order, dropping the farthest once the array is full.
        int32_t slot = count < VoxelEngine::kMaxEntityLights ? count : VoxelEngine::kMaxEntityLights - 1;
        if (count == VoxelEngine::kMaxEntityLights && candidate.distance >= found[slot].distance) {
            continue;
        }
        while (slot > 0 && found[slot - 1].distance > candidate.distance) {
            found[slot] = found[slot - 1];
            --slot;
        }
        found[slot] = candidate;
        if (count < VoxelEngine::kMaxEntityLights) ++count;
    }
    const int32_t written = count < capacity ? count : capacity;
    for (int32_t i = 0; i < written; ++i) out[i] = found[i].light;
    return written;
}

bool MobSim::kill_first(ItemDrops& drops) {
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead) continue;
        body->fight.health = 0.0f;
        body->fight.dead = true;
        finish_death(*body, drops);
        return true;
    }
    return false;
}

int32_t MobSim::alive_count() const {
    int32_t alive = 0;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (!body->dead) ++alive;
    }
    return alive;
}

void MobSim::roll_kit(MobBody& body) {
    const VoxelEngine::MobAttributes& attributes = *body.attributes;
    if (attributes.offhand_item.empty()) return;
    // The item's id: a block first, then an item, the lookup order in `core/crafting.cpp`.
    int32_t id = VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(
        attributes.offhand_item.c_str());
    if (id == static_cast<int32_t>(VoxelEngine::BlockIDs::AIR)) {
        id = VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(
            attributes.offhand_item.c_str());
    }
    if (id <= 0) {
        std::printf("[v1] mob: %s names an offhand '%s' nothing knows\n", body.name.c_str(),
                    attributes.offhand_item.c_str());
        std::fflush(stdout);
        return;
    }
    const bool forced = forced_offhand_roll_ >= 0.0f;
    const double roll = forced ? static_cast<double>(forced_offhand_roll_)
                               : std::uniform_real_distribution<double>(0.0, 1.0)(rng_);
    body.offhand = VoxelEngine::mob_equipment::roll(id, attributes.offhand_chance, roll).offhand;
    body.kit_reported = true;
    // The dice line either way: a run with an empty hand is a roll that lost, not a mob with no
    // entry, and a screenshot cannot tell those apart.
    std::printf("[v1] mob: %s offhand roll %.3f%s of %.2f for %s -- %s\n", body.name.c_str(), roll,
                forced ? " (forced)" : "",
                static_cast<double>(attributes.offhand_chance), attributes.offhand_item.c_str(),
                body.offhand > 0 ? "carries it" : "empty hand");
    std::fflush(stdout);
}


} // namespace VoxelEngine
