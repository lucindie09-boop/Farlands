// V1's mob bodies: see vk_mobs.hpp. The data is the game's, the movement is the game's, the pace
// is the game's rule, the parts are the game's model; only the wish and the tint are V1's.

#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_mob_files.hpp"
#include "tools/vk/vk_skin_pass.hpp"

#include "core/skin_pixels.hpp"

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
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_mobs_shade.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_player.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace vk1 {
namespace detail {
namespace {

using mob_files::read_text;

// The body's light is the light of the CELL each part stands in, through the game's own rule -- the
// packed word, the mesher's brightness curve and the face table. Those three steps live in
// `tools/vk/vk_mobs_shade.hpp`, beside the file that uses them.

} // namespace

bool Mobs::load() {
    if (loaded_) return true;
    // The kit's names are items: `data/items.json` through the game's own registry, so
    // `torch` resolves to the item the game's mobs carry. The registry APPENDS on every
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
    // The loot tables, so a death has something to roll: the game's file, the game's parser.
    const std::string loot_text = read_text("data/loot_tables.json");
    if (loot_text.empty() ||
        !VoxelEngine::LootRegistry::get_instance().load_from_json(loot_text, &error)) {
        std::printf("[v1] mob: data/loot_tables.json did not load (%s), a death leaves nothing\n",
                    error.c_str());
    }
    loaded_ = true;
    std::printf("[v1] mob: %d mobs, %d behaviour profiles, from the game's own two-file load\n",
                static_cast<int>(VoxelEngine::MobRegistry::get_instance().mob_count()),
                static_cast<int>(
                    VoxelEngine::BehaviorRegistry::get_instance().active().profile_count()));

    // The body itself, from the file the game imports. Its parts are drawn by `draw_parts`; the
    // print is the number that says the reader found them.
    const std::string obj_text = read_text("assets/models/Goblin.obj");
    if (obj_text.empty()) {
        std::printf("[v1] mob: assets/models/Goblin.obj not found, no parts to draw\n");
        std::fflush(stdout);
        return false;
    }
    if (!VoxelEngine::obj::parse(obj_text, model_, &error)) {
        std::printf("[v1] mob: Goblin.obj did not parse: %s\n", error.c_str());
        std::fflush(stdout);
        return false;
    }
    model_loaded_ = true;
    // The goblin's file is the one `load` reads; a second name reads its own on the way in.
    push_model("assets/models/Goblin.obj", "goblin", model_);
    std::printf("[v1] mob: Goblin.obj -- %d parts, %d triangles, bounds "
                "x %.2f..%.2f, y %.2f..%.2f, z %.2f..%.2f, %.3f blocks tall\n",
                static_cast<int>(model_.parts.size()), static_cast<int>(model_.triangle_count()),
                static_cast<double>(model_.min.x), static_cast<double>(model_.max.x),
                static_cast<double>(model_.min.y), static_cast<double>(model_.max.y),
                static_cast<double>(model_.min.z), static_cast<double>(model_.max.z),
                static_cast<double>(model_.height()));
    std::fflush(stdout);
    return true;
}


bool Mobs::spawn_at(const std::string& name, const farlands::Vec3& feet) {
    if (!load()) return false;
    if (!model_loaded_) {
        std::printf("[v1] mob: no model loaded, %s cannot be placed\n", name.c_str());
        std::fflush(stdout);
        return false;
    }
    const VoxelEngine::MobAttributes* attributes =
        VoxelEngine::MobRegistry::get_instance().find(name);
    if (attributes == nullptr) {
        std::printf("[v1] mob: no entry '%s' in data/mobs.json\n", name.c_str());
        std::fflush(stdout);
        return false;
    }
    auto body = std::make_unique<Body>();
    body->name = name;
    body->attributes = attributes;
    body->spawn = feet;
    body->sim.reset(feet);
    body->facing_target = body->facing;
    body->model_index = model_for(name);
    if (body->model_index < 0) return false;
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

farlands::Vec3 Mobs::first_body_feet() const {
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->dead) return body->drawn_position();
    }
    return farlands::Vec3{0.0f, 0.0f, 0.0f};
}

farlands::Vec3 Mobs::body_feet(int32_t index) const {
    int32_t seen = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        if (seen == index) return body->drawn_position();
        ++seen;
    }
    return farlands::Vec3{0.0f, 0.0f, 0.0f};
}

bool Mobs::body_label(int32_t index, const char** name, const char** state) const {
    int32_t seen = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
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

int32_t Mobs::carried_lights(const farlands::Vec3& eye, VoxelEngine::EntityLight* out,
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
    for (const std::unique_ptr<Body>& body : bodies_) {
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

bool Mobs::kill_first(ItemDrops& drops) {
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        body->fight.health = 0.0f;
        body->fight.dead = true;
        finish_death(*body, drops);
        return true;
    }
    return false;
}

int32_t Mobs::alive_count() const {
    int32_t alive = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->dead) ++alive;
    }
    return alive;
}

void Mobs::roll_kit(Body& body) {
    const VoxelEngine::MobAttributes& attributes = *body.attributes;
    if (attributes.offhand_item.empty()) return;
    // The item's id: a block first, then an item, the game's own order (`core/crafting.cpp`).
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

void Mobs::set_sky_light(float intensity, const float colour[3]) {
    // The runner's own sky: the daylight factor the terrain multiplies its sky channel by, and the
    // tint it adds. Clamped here because a body's colour has nowhere to go past 1.0 anyway.
    sky_light_intensity_ = std::clamp(intensity, 0.0f, 1.0f);
    for (int channel = 0; channel < 3; ++channel) {
        sky_light_colour_[channel] =
            std::clamp(colour != nullptr ? colour[channel] : 1.0f, 0.0f, 1.0f);
    }
}


} // namespace detail
} // namespace vk1
