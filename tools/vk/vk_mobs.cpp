// V1's mob bodies: see vk_mobs.hpp. The data is the game's, the movement is the game's, the pace is
// the game's rule; only the wish direction and the rectangle are V1's.

#include "tools/vk/vk_mobs.hpp"

#include "core/block_types.hpp"
#include "core/mob_behavior.hpp"
#include "core/mob_pace.hpp"
#include "engine/collision_resolver.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace vk1 {
namespace detail {
namespace {

// The projection's own scale for a 70-degree vertical field of view, as in vk_items.cpp.
constexpr float kProjectionTangent = 0.7002f;

// The atlas layer of a block's own icon face: the same lookup the drops use.
uint8_t atlas_layer(int32_t block_id) {
    return static_cast<uint8_t>(VoxelEngine::BlockRegistry::get_instance()
                                    .get_block(static_cast<VoxelEngine::BlockID>(block_id))
                                    .texture_indices[2]);
}

// One data file's bytes, or an empty string. The same reader vk_worldgen.cpp uses: V1 runs from
// the tree's root, where `data/` is.
std::string read_text(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::string();
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

// A world point to framebuffer pixels, or false when it is behind the eye or off the screen.
bool project(const float m[16], const farlands::Vec3& at, float width, float height, float& x,
             float& y, float& depth) {
    const float cx = m[0] * at.x + m[4] * at.y + m[8] * at.z + m[12];
    const float cy = m[1] * at.x + m[5] * at.y + m[9] * at.z + m[13];
    const float cw = m[3] * at.x + m[7] * at.y + m[11] * at.z + m[15];
    if (cw <= 0.001f) return false;
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    if (ndc_x < -1.2f || ndc_x > 1.2f || ndc_y < -1.2f || ndc_y > 1.2f) return false;
    x = (ndc_x * 0.5f + 0.5f) * width;
    y = (0.5f - ndc_y * 0.5f) * height;
    depth = cw;
    return true;
}

// Where a body can stand at (x, z): the same scan the player's spawn uses -- down from the top of
// the world to the first solid cell, then up until the standing box is clear. A column with no
// ground yet answers false, and the caller asks again next frame.
bool place_on_ground(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                     float x, float z, int32_t top, farlands::Vec3& feet) {
    const int32_t block_x = static_cast<int32_t>(std::floor(x));
    const int32_t block_z = static_cast<int32_t>(std::floor(z));
    // Down from `top`, not from the sky: scanning from the top of the world puts a mob on the
    // leaves of a tree, five blocks over the player's head, which is where the first run put it.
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
    loaded_ = true;
    std::printf("[v1] mob: %d mobs, %d behaviour profiles, from the game's own two-file load\n",
                static_cast<int>(VoxelEngine::MobRegistry::get_instance().mob_count()),
                static_cast<int>(VoxelEngine::BehaviorRegistry::get_instance().active().profile_count()));
    std::fflush(stdout);
    return true;
}

void Mobs::drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                 const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
                 bool world_settled, const std::string& name) {
    if (name.empty()) return;
    if (!load()) return;
    if (bodies_.empty()) {
        // Beside the player and a little in front, so a shot can see it: the drop's spawn point
        // is one block up, and a mob's feet go on the ground under it once the world is there.
        if (!world_settled) return;
        const VoxelEngine::MobAttributes* attributes =
            VoxelEngine::MobRegistry::get_instance().find(name);
        if (attributes == nullptr) {
            std::printf("[v1] mob: no entry '%s' in data/mobs.json\n", name.c_str());
            std::fflush(stdout);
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

    VoxelEngine::PlayerInput input;
    input.wish_direction = wish;
    input.yaw = std::atan2(wish.x, -wish.z);
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->sim.is_on_floor()) {
            const farlands::Vec3 before = body->sim.get_position();
            // The ticks this frame is worth: the sim's own 20 Hz clock, as the player's body uses.
            body->sim.accumulate_and_tick(delta, input, resolver, body->attributes->step_height,
                                          static_cast<float>(VoxelEngine::mob_pace::speed_multiplier(
                                              body->attributes->speed, "chasing")));
            const farlands::Vec3 after = body->sim.get_position();
            (void)before;
            // How far it is from where it started, on the ground plane: the number a reader can
            // check against the two positions printed beside it.
            body->walked = static_cast<double>(std::hypot(after.x - body->spawn.x, after.z - body->spawn.z));
        } else {
            // In the air, gravity still runs: a body that fell from the spawn has to land.
            body->sim.accumulate_and_tick(delta, input, resolver, body->attributes->step_height,
                                          static_cast<float>(VoxelEngine::mob_pace::speed_multiplier(
                                              body->attributes->speed, "chasing")));
        }
    }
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

int32_t Mobs::draw(UiRenderer& ui, VkExtent2D extent, const float view_projection[16]) const {
    if (bodies_.empty()) return 0;
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    int32_t drawn = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        float x = 0.0f;
        float y = 0.0f;
        float depth = 0.0f;
        // The feet: the rectangle is the body's box, standing on the ground it stands on.
        const farlands::Vec3 feet = body->sim.get_position();
        if (!project(view_projection, feet, width, height, x, y, depth)) continue;
        const float scale = 0.5f * height / (depth * kProjectionTangent);
        const float box_width = VoxelEngine::PlayerSim::STANDING_SIZE.x * scale;
        const float box_height = body->attributes->height * scale;
        if (box_height < 4.0f) continue;
        // The body is an OBJ V1 cannot read yet, so it is drawn as a billboard of one block's
        // atlas layer, sized to its own box: where the body is, not what it looks like. The
        // HUD's icon quad is the path the drops already prove, so this shares their draw call.
        const uint8_t layer = atlas_layer(1);
        ui.add_block_icon(x - box_width * 0.5f, y - box_height, box_height, layer,
                          UiColour{200, 170, 150, 255});
        ++drawn;
    }
    return drawn;
}

void Mobs::print_summary() const {
    if (bodies_.empty()) return;
    for (const std::unique_ptr<Body>& body : bodies_) {
        const farlands::Vec3 at = body->sim.get_position();
        std::printf("[v1] mob: %s is %.2f blocks from %.2f,%.2f,%.2f, standing at "
                    "%.2f,%.2f,%.2f (%s)\n",
                    body->name.c_str(), body->walked, static_cast<double>(body->spawn.x),
                    static_cast<double>(body->spawn.y), static_cast<double>(body->spawn.z),
                    static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z),
                    body->sim.is_on_floor() ? "on the floor" : "not on the floor");
    }
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
