// V1's mob bodies: see vk_mobs.hpp. The data is the game's, the movement is the game's, the pace
// is the game's rule, the parts are the game's model; only the wish and the tint are V1's.

#include "tools/vk/vk_mobs.hpp"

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

// One data file's bytes, or an empty string. The same reader vk_worldgen.cpp uses: V1 runs from
// the tree's root, where `data/` and `assets/` are.
std::string read_text(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::string();
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

// The one light the body's faces are shaded by, pointing up and a little to the side: enough for
// a back to be darker than a cheek, which is what makes a flat-shaded model read as a body.
constexpr float kLight[3] = {0.35f, 0.86f, 0.37f};
// The skin the parts are tinted with, before the light. `Goblin.png` is a greenish brown.
constexpr float kSkin[3] = {0.62f, 0.58f, 0.42f};

// Radians to degrees, for the rig's own line: a reader checks 80 and 57, not 1.396 and 0.995.
double degrees_of(double radians) { return radians * 180.0 / 3.14159265358979323846; }

farlands::Vec3 cross(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

farlands::Vec3 sub(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

// Where a body can stand at (x, z): the same scan the player's spawn uses -- down from `top` to
// the first solid cell, then up until the standing box is clear. A column with no ground yet
// answers false, and the caller asks again next frame.
bool place_on_ground(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                     float x, float z, int32_t top, farlands::Vec3& feet) {
    const int32_t block_x = static_cast<int32_t>(std::floor(x));
    const int32_t block_z = static_cast<int32_t>(std::floor(z));
    for (int32_t y = std::min(top, VoxelEngine::WORLD_HEIGHT_Y - 1); y > 0; --y) {
        if (static_cast<VoxelEngine::BlockID>(map.get_block_world(block_x, y, block_z)) ==
            VoxelEngine::BlockIDs::AIR) {
            continue;
        }
        for (int32_t lift = 1; lift <= 4; ++lift) {
            const farlands::Vec3 candidate{std::floor(x) + 0.5f,
                                           static_cast<float>(y + lift) + 0.02f,
                                           std::floor(z) + 0.5f};
            const farlands::Aabb box(candidate, VoxelEngine::PlayerSim::STANDING_SIZE);
            if (lift == 4 || !resolver.is_aabb_solid(box)) {
                feet = candidate;
                return true;
            }
        }
    }
    return false;
}

} // namespace

bool Mobs::load() {
    if (loaded_) return true;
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

void Mobs::drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                 const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
                 bool world_settled, const std::string& name, PlayerBody* player,
                 ItemDrops& drops) {
    if (name.empty()) return;
    if (!load()) return;
    if (bodies_.empty()) {
        if (!world_settled) return;
        const VoxelEngine::MobAttributes* attributes =
            VoxelEngine::MobRegistry::get_instance().find(name);
        if (attributes == nullptr) {
            if (!missing_reported_) {
                missing_reported_ = true;
                std::printf("[v1] mob: no entry '%s' in data/mobs.json\n", name.c_str());
                std::fflush(stdout);
            }
            return;
        }
        auto body = std::make_unique<Body>();
        body->name = name;
        body->attributes = attributes;
        // On the ground beside the player, the way the player's own body is placed: the feet go
        // one block above the first solid cell and up until the box is clear.
        if (!place_on_ground(map, resolver, eye.x + 3.5f, eye.z,
                             static_cast<int32_t>(std::floor(eye.y - 1.0f)), body->spawn)) {
            return;
        }
        body->sim.reset(body->spawn);
        body->fight.health = attributes->health;
        body->wish = wish;
        // The mob's own numbers, through the same sim knobs the goblin node sets from the same file.
        body->sim.set_body_height(attributes->height);
        body->sim.set_safe_fall_distance(attributes->safe_fall_distance);
        body->sim.set_fall_damage_multiplier(attributes->fall_damage_multiplier);
        body->sim.set_knockback_resistance(attributes->knockback_resistance);
        const double pace = VoxelEngine::mob_pace::move_speed(attributes->speed, "chasing");
        std::printf("[v1] mob: %s at %.2f,%.2f,%.2f -- height %.2f, speed %.2f (%.2f blocks/s, "
                    "%.2f of the player's walk), health %.1f, damage %.1f\n",
                    name.c_str(), static_cast<double>(body->spawn.x),
                    static_cast<double>(body->spawn.y), static_cast<double>(body->spawn.z),
                    static_cast<double>(attributes->height),
                    static_cast<double>(attributes->speed), pace,
                    VoxelEngine::mob_pace::speed_multiplier(attributes->speed, "chasing"),
                    static_cast<double>(attributes->health),
                    static_cast<double>(attributes->damage));
        std::fflush(stdout);
        bodies_.push_back(std::move(body));
        return;
    }

    for (const std::unique_ptr<Body>& body : bodies_) {
        // The decisions this frame is worth: the same 20 Hz clock the bodies move on, counted
        // here so the frame rate cannot change how often a mob thinks or how often it swings.
        body->tick_accum += delta;
        const int32_t ticks =
            static_cast<int32_t>(body->tick_accum / VoxelEngine::mob_loop::kTickSeconds);
        body->tick_accum -= static_cast<double>(ticks) * VoxelEngine::mob_loop::kTickSeconds;
        for (int32_t i = 0; i < ticks; ++i) {
            step_body(*body, map, eye, wish, player, drops);
        }
    }

    // D3: the timed spawn is V1's own rule, not the game's, so it runs only when a run asks.
    if (!timed_spawn_reported_) {
        timed_spawn_reported_ = true;
        std::printf("[v1] mob: timed spawn %s -- %s\n", timed_spawn_ ? "on" : "off",
                    timed_spawn_ ? "one every 200 ticks, 4 at most"
                                : "one body from --mob, none arrives by itself");
        std::fflush(stdout);
    }
    if (timed_spawn_) {
        spawn_if_due(map, eye, delta, world_settled, player);
    }

    VoxelEngine::PlayerInput input;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        // The route's next cell, as the body stands now: what it is walking at, and what it would
        // have to climb to get there. `step_body` (vk_mob_fight.cpp) builds the wish; this adjusts
        // it for a way that goes up, because a wish along the ground plane cannot climb.
        const farlands::Vec3 feet = body->sim.get_position();
        if (body->route_at < body->route.size()) {
            const farlands::Vec3& next = body->route[body->route_at];
            const double rise = static_cast<double>(next.y) - static_cast<double>(feet.y);
            const double flat =
                std::hypot(static_cast<double>(next.x - feet.x),
                           static_cast<double>(next.z - feet.z));
            if (rise > 0.05 && flat > 0.05) {
                // At the cell itself: the body walks into the step, which is where a jump has a
                // wall to leave from, instead of strolling past under it.
                body->wish = farlands::Vec3{static_cast<float>((next.x - feet.x) / flat), 0.0f,
                                            static_cast<float>((next.z - feet.z) / flat)};
            }
            VoxelEngine::mob_jump::Query query;
            query.speed = body->speed;
            query.next_rise = rise;
            query.distance = flat;
            query.route_rises =
                body->route_at + 1 < body->route.size() &&
                static_cast<double>(body->route[body->route_at + 1].y) >
                    static_cast<double>(next.y) + 0.05;
            query.on_ground = body->sim.is_on_floor();
            // Pressed: the body wants to walk but is barely moving, which is what a wall under a
            // step looks like from here. The sim keeps no such flag of its own.
            query.pressed = rise > 0.05 && body->speed < VoxelEngine::mob_jump::kHopMinSpeed;
            query.runup_ticks = body->runup_ticks;
            if (VoxelEngine::mob_jump::wants_jump(query)) {
                body->sim.queue_jump();
                ++body->jumps;
                body->runup_ticks = 0;
                std::printf("[v1] mob: %s jumps at %.2f blocks up (jump %d)\n",
                            body->name.c_str(), rise, body->jumps);
                std::fflush(stdout);
            } else if (rise > 0.05) {
                ++body->runup_ticks;
            } else {
                body->runup_ticks = 0;
            }
        } else {
            body->runup_ticks = 0;
        }
        input.wish_direction = body->wish;
        input.yaw = std::atan2(body->wish.x, -body->wish.z);
        // The ticks this frame is worth: the sim's own 20 Hz clock, as the player's body uses.
        body->sim.accumulate_and_tick(
            delta, input, resolver, body->attributes->step_height,
            static_cast<float>(
                VoxelEngine::mob_pace::speed_multiplier(body->attributes->speed, "chasing")));
        const farlands::Vec3 at = body->sim.get_position();
        body->walked = static_cast<double>(std::hypot(at.x - body->spawn.x, at.z - body->spawn.z));
        // The sim's velocity is blocks a tick; the walk amount wants blocks a second.
        const farlands::Vec3 velocity = body->sim.get_velocity();
        body->speed = std::hypot(static_cast<double>(velocity.x), static_cast<double>(velocity.z)) *
                      VoxelEngine::mob_rig::kTickRate;
        VoxelEngine::mob_rig::advance(body->swing,
                                      VoxelEngine::mob_rig::amount_for_speed(body->speed), delta);
    }
    bodies_.erase(std::remove_if(bodies_.begin(), bodies_.end(),
                                 [](const std::unique_ptr<Body>& body) { return body->dead; }),
                  bodies_.end());
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->reported && body->sim.is_on_floor()) {
            body->reported = true;
            const farlands::Vec3 at = body->sim.get_position();
            std::printf("[v1] mob: %s landed on the ground at %.2f,%.2f,%.2f\n", body->name.c_str(),
                        static_cast<double>(at.x), static_cast<double>(at.y),
                        static_cast<double>(at.z));
            std::fflush(stdout);
        }
    }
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

int32_t Mobs::alive_count() const {
    int32_t alive = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->dead) ++alive;
    }
    return alive;
}

void Mobs::draw_parts(Overlay& overlay, const farlands::Vec3& eye) const {
    if (bodies_.empty() || !model_loaded_) return;
    struct Triangle {
        farlands::Vec3 a;
        farlands::Vec3 b;
        farlands::Vec3 c;
        float colour[3];
        float depth;
    };
    std::vector<Triangle> triangles;
    triangles.reserve(model_.triangle_count() * bodies_.size());
    for (const std::unique_ptr<Body>& body : bodies_) {
        const farlands::Vec3 feet = body->sim.get_position();
        // The limbs, in the file's own order: the two `leg` parts and the two `arm` parts swing
        // opposed, the legs with the arms. Everything else is drawn where the file put it.
        int32_t legs_seen = 0;
        int32_t arms_seen = 0;
        const double leg = VoxelEngine::mob_rig::leg_angle(body->swing);
        const double arm = VoxelEngine::mob_rig::arm_angle(body->swing);
        for (size_t part_index = 0; part_index < model_.parts.size(); ++part_index) {
            const VoxelEngine::obj::Part& part = model_.parts[part_index];
            double angle = 0.0;
            if (part.name == "leg") {
                angle = legs_seen++ == 0 ? leg : -leg;
            } else if (part.name == "arm") {
                angle = arms_seen++ == 0 ? -arm : arm;
            }
            // A limb turns about its own top: the hip of a leg, the shoulder of an arm -- where
            // Blockbench puts a limb's joint, and the reason the player's model has its pivots
            // re-baked.
            const double joint_y = static_cast<double>(part.max.y);
            const double joint_z = 0.5 * (static_cast<double>(part.min.z) + static_cast<double>(part.max.z));
            // `.mtl` is not read, so a part's share of the skin comes from its place in the file:
            // two legs read as two legs instead of one flat colour.
            const float tint = 0.86f + 0.14f * static_cast<float>(part_index % 3);
            for (size_t i = 0; i + 2 < part.triangles.size(); i += 3) {
                Triangle triangle;
                const auto place = [&feet](const farlands::Vec3& local) {
                    return farlands::Vec3{feet.x + local.x, feet.y + local.y, feet.z + local.z};
                };
                const auto limb = [angle, joint_y, joint_z](const farlands::Vec3& local) {
                    if (angle == 0.0) return local;
                    const VoxelEngine::mob_rig::TurnedYZ turned = VoxelEngine::mob_rig::turn_about_x(
                        local.y, local.z, static_cast<float>(joint_y),
                        static_cast<float>(joint_z), angle);
                    return farlands::Vec3{local.x, turned.y, turned.z};
                };
                triangle.a = place(limb(part.triangles[i]));
                triangle.b = place(limb(part.triangles[i + 1]));
                triangle.c = place(limb(part.triangles[i + 2]));
                const farlands::Vec3 normal =
                    cross(sub(triangle.b, triangle.a), sub(triangle.c, triangle.a));
                const float length =
                    std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
                // A model's winding is the exporter's business, so the light is taken on the
                // absolute dot: a face is lit whichever way it is wound.
                const float facing =
                    length > 1e-6f
                        ? std::fabs((normal.x * kLight[0] + normal.y * kLight[1] +
                                     normal.z * kLight[2]) /
                                    length)
                        : 0.0f;
                const float light = (0.55f + 0.45f * facing) * tint;
                for (int channel = 0; channel < 3; ++channel) {
                    triangle.colour[channel] = std::min(1.0f, kSkin[channel] * light);
                }
                const farlands::Vec3 centre{(triangle.a.x + triangle.b.x + triangle.c.x) / 3.0f,
                                            (triangle.a.y + triangle.b.y + triangle.c.y) / 3.0f,
                                            (triangle.a.z + triangle.b.z + triangle.c.z) / 3.0f};
                const farlands::Vec3 to_eye = sub(centre, eye);
                triangle.depth = to_eye.x * to_eye.x + to_eye.y * to_eye.y + to_eye.z * to_eye.z;
                triangles.push_back(triangle);
            }
        }
    }
    // Far first: the overlay's pipeline tests the world's depth but writes none of its own, so the
    // order here is what decides which part of the body covers which.
    std::sort(triangles.begin(), triangles.end(),
              [](const Triangle& left, const Triangle& right) { return left.depth > right.depth; });
    for (const Triangle& triangle : triangles) {
        overlay.add_triangle(triangle.a, triangle.b, triangle.c, triangle.colour);
    }
}

void Mobs::print_summary() const {
    if (bodies_.empty()) return;
    for (const std::unique_ptr<Body>& body : bodies_) {
        const farlands::Vec3 at = body->sim.get_position();
        std::printf("[v1] mob: %s is %.2f blocks from %.2f,%.2f,%.2f, standing at "
                    "%.2f,%.2f,%.2f (%s)\n",
                    body->name.c_str(), body->walked, static_cast<double>(body->spawn.x),
                    static_cast<double>(body->spawn.y), static_cast<double>(body->spawn.z),
                    static_cast<double>(at.x), static_cast<double>(at.y),
                    static_cast<double>(at.z),
                    body->sim.is_on_floor() ? "on the floor" : "not on the floor");

        // What the walk did to the parts: the first leg's lowest corner at two moments a quarter
        // cycle apart, so the line is a distance between two poses rather than a claim.
        const VoxelEngine::obj::Part* leg_part = nullptr;
        for (const VoxelEngine::obj::Part& part : model_.parts) {
            if (part.name == "leg") {
                leg_part = &part;
                break;
            }
        }
        const double leg_degrees = degrees_of(VoxelEngine::mob_rig::leg_angle(body->swing));
        if (leg_part == nullptr || leg_part->triangles.empty()) {
            std::printf("[v1] rig: %s has no 'leg' part to swing\n", body->name.c_str());
            continue;
        }
        // The corner that hangs lowest: the toe the swing moves most.
        farlands::Vec3 toe = leg_part->triangles[0];
        for (const farlands::Vec3& point : leg_part->triangles) {
            if (point.y < toe.y) toe = point;
        }
        const double joint_y = static_cast<double>(leg_part->max.y);
        const double joint_z =
            0.5 * (static_cast<double>(leg_part->min.z) + static_cast<double>(leg_part->max.z));
        VoxelEngine::mob_rig::Swing later = body->swing;
        later.run_time += VoxelEngine::mob_rig::kCycleSeconds / 4.0;
        const auto turned = [joint_y, joint_z](const VoxelEngine::mob_rig::Swing& swing,
                                               const farlands::Vec3& point) {
            return VoxelEngine::mob_rig::turn_about_x(
                point.y, point.z, static_cast<float>(joint_y), static_cast<float>(joint_z),
                VoxelEngine::mob_rig::leg_angle(swing));
        };
        const VoxelEngine::mob_rig::TurnedYZ now = turned(body->swing, toe);
        const VoxelEngine::mob_rig::TurnedYZ after = turned(later, toe);
        std::printf("[v1] rig: walk %.2f of whole (%.2f blocks/s), leg %+.1f deg; the first leg's "
                    "lowest corner moved %.3f blocks between %.3f s (y %.3f, z %.3f) and "
                    "%.3f s (y %.3f, z %.3f)\n",
                    body->swing.amount, body->speed, leg_degrees,
                    static_cast<double>(std::hypot(static_cast<double>(after.y - now.y),
                                                   static_cast<double>(after.z - now.z))),
                    body->swing.run_time, static_cast<double>(now.y), static_cast<double>(now.z),
                    later.run_time, static_cast<double>(after.y), static_cast<double>(after.z));
    }
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
