// The frame loop's small transfer jobs. See vk_scene_session.hpp.

#include "tools/vk/vk_scene_session.hpp"

#include "tools/vk/vk_chat.hpp"
#include "tools/vk/vk_hud.hpp"
#include "tools/vk/vk_mobs.hpp"
#include "tools/vk/vk_player.hpp"
#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_worldgen.hpp"
#include "tools/vk/vk_window.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace {

// The line `/tp` and `/coords` speak, in the game's own shape and rounded to two places.
std::string position_line(const Camera& camera) {
    char text[160];
    std::snprintf(text, sizeof(text), "%.2f,%.2f,%.2f (yaw %.1f, pitch %.1f)",
                  static_cast<double>(camera.x), static_cast<double>(camera.y),
                  static_cast<double>(camera.z),
                  static_cast<double>(camera.yaw / kDegreesToRadians),
                  static_cast<double>(camera.pitch / kDegreesToRadians));
    return text;
}

} // namespace

struct ChatSession {
    ChatHooks hooks;
};

void install_chat(Hud& hud, const ChatWorld& world) {
    static ChatSession session;
    session.hooks.teleport = [world](double x, double y, double z, bool turn, double yaw,
                                     double pitch) -> std::string {
        if (world.camera == nullptr) return "not available in this run";
        const farlands::Vec3 feet{static_cast<float>(x), static_cast<float>(y),
                                  static_cast<float>(z)};
        if (world.body != nullptr && world.body->spawned()) {
            world.body->teleport(feet);
        }
        world.camera->x = feet.x;
        world.camera->y = feet.y + 1.62f;
        world.camera->z = feet.z;
        if (turn) {
            world.camera->yaw = static_cast<float>(yaw) * kDegreesToRadians;
            // The look's own clamp, so `/tp` cannot ask for a pitch the camera refuses.
            const float clamped = static_cast<float>(pitch) < -89.9f
                                      ? -89.9f
                                      : (static_cast<float>(pitch) > 89.9f ? 89.9f : pitch);
            world.camera->pitch = clamped * kDegreesToRadians;
        }
        return "Teleported to " + position_line(*world.camera);
    };
    session.hooks.position = [world]() -> std::string {
        if (world.camera == nullptr) return "not available in this run";
        return position_line(*world.camera);
    };
    session.hooks.fly = [world](bool speed_given, double speed) -> std::string {
        if (world.free_fly == nullptr) return "not available in this run";
        *world.free_fly = !*world.free_fly;
        if (speed_given) {
            // The free camera has one speed pair (24 and 120 blocks a second); a number the
            // run cannot honour is said rather than silently ignored.
            return std::string(*world.free_fly ? "Flying" : "Walking") +
                   " -- the free camera keeps its own 24/120 blocks a second";
        }
        return *world.free_fly ? "Flying" : "Walking";
    };
    session.hooks.summon = [world](const std::string& mob, int32_t amount) -> std::string {
        if (world.mobs == nullptr || world.camera == nullptr) return "not available in this run";
        int32_t placed = 0;
        for (int32_t i = 0; i < amount; ++i) {
            const farlands::Vec3 feet{world.camera->x + static_cast<float>(i) * 0.8f,
                                      world.camera->y - 1.62f, world.camera->z};
            if (world.mobs->spawn_at(mob, feet)) ++placed;
        }
        if (placed == 0) return "No mob named '" + mob + "' in data/mobs.json";
        return "Summoned " + std::to_string(placed) + " " + mob;
    };
    hud.chat().set_hooks(&session.hooks);
}

void run_chat_script(Hud& hud, VoxelEngine::Inventory& inventory,
                     const std::vector<std::string>& lines) {
    for (const std::string& line : lines) {
        hud.chat().open();
        for (const char c : line) {
            hud.chat().on_char(static_cast<uint32_t>(static_cast<unsigned char>(c)));
        }
        const size_t before = hud.chat().messages().size();
        hud.chat().submit(inventory);
        std::printf("[v1] chat> %s\n", line.c_str());
        const auto& messages = hud.chat().messages();
        for (size_t i = before; i < messages.size(); ++i) {
            std::printf("       %s\n", messages[i].text.c_str());
        }
    }
    hud.chat().clear_log();
}

void maybe_kill_first(Mobs& mobs, ItemDrops& drops, bool wanted) {
    static bool done = false;
    if (!wanted || done || mobs.empty()) return;
    done = true;
    mobs.kill_first(drops);
}

void feed_hurt(Hud& hud, const PlayerBody* body) {
    if (body == nullptr) {
        hud.set_hurt(0.0f);
        return;
    }
    const bool low = body->health() > 0 && body->health() <= 6;
    const float hurt = std::min(1.0f, static_cast<float>(body->hurt_anim_ticks()) / 10.0f);
    hud.set_hurt(low ? 0.7f : hurt);
}

void frame_debug(Hud& hud, Window* window, double dt) {
    hud.handle_debug_key(window);
    hud.frame_tick(dt);
}

void feed_debug(Hud& hud, const Camera& camera, int32_t chunks, int32_t surfaces,
                int32_t render_distance, double frame_ms, double gpu_ms, int32_t draws) {
    // The device's counters are zeroed at the start of the frame this panel is drawn
    // inside, so it shows the frame before this one -- one frame late, as the game's does.
    static int32_t last_surfaces = 0;
    static int32_t last_draws = 0;
    Hud::DebugReadings readings;
    readings.fps = hud.fps();
    readings.frame_ms = frame_ms;
    readings.gpu_ms = gpu_ms;
    readings.chunks = chunks;
    readings.surfaces = last_surfaces;
    readings.draws = last_draws;
    last_surfaces = surfaces;
    last_draws = draws;
    readings.x = camera.x;
    readings.y = camera.y;
    readings.z = camera.z;
    readings.render_distance = render_distance;
    readings.version = "v0.1";
    hud.set_debug_readings(readings);
}

int run_biome_probe(const Options& options) {
    const VoxelEngine::ChunkGenerator generator = make_generator();
    if (options.biome_fields == 2) {
        print_biome_at(generator, static_cast<int32_t>(options.biome_at[0]),
                       static_cast<int32_t>(options.biome_at[1]));
    }
    if (!options.nearest_biome.empty()) {
        print_nearest_biome(generator, options.nearest_biome.c_str(),
                            static_cast<int32_t>(options.biome_at[0]),
                            static_cast<int32_t>(options.biome_at[1]));
    }
    return 0;
}

} // namespace detail
} // namespace vk1
