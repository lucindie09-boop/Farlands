// The chat's hooks into the world, split from vk_scene_session.cpp at the line cap: the
// four helpers its lambdas share, the hooks themselves, and the `--chat-line` script.
// See vk_scene_session.hpp for the declarations and the ChatWorld they read.

#include "src/client/app/vk_scene_session.hpp"

#include "core/platform.hpp"
#include "src/client/ui/vk_chat.hpp"
#include "src/client/ui/vk_chat_world.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/app/vk_hud.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/app/vk_scene_report.hpp"
#include "src/client/render/vk_stream.hpp"
#include "src/client/base/vk_texture_sources.hpp"
#include "src/client/ui/vk_tools_screen.hpp"
#include "world/worldgen_files.hpp"

#include "world/block_editor.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// `chat_internal.hpp::wrap_degrees`: the yaw /coords prints and /tp reads back, into
// (-180, 180].
double wrap_degrees(double degrees) {
    double wrapped = std::fmod(degrees + 180.0, 360.0);
    if (wrapped < 0.0) {
        wrapped += 360.0;
    }
    return wrapped - 180.0;
}

// The `/tp` line `/coords` copies: feet position and look, two decimal places, the shape
// `chat_commands.cpp::command_coords` emits. The camera's y is the eye, so the feet are 1.62
// under it -- the same offset the teleport hook adds back.
std::string tp_line(const Camera& camera) {
    char text[160];
    const double yaw = wrap_degrees(static_cast<double>(camera.yaw) / kDegreesToRadians);
    const double pitch = static_cast<double>(camera.pitch) / kDegreesToRadians;
    std::snprintf(text, sizeof(text), "/tp %.2f %.2f %.2f %.2f %.2f",
                  static_cast<double>(camera.x),
                  static_cast<double>(camera.y) - 1.62,
                  static_cast<double>(camera.z), yaw, pitch);
    return text;
}

// The `/tp` answer (`command_tp`): whole blocks of the asked-for spot, and the
// facing only when one was given, degrees wrapped and truncated.
std::string teleported_line(double x, double y, double z, bool turn, double yaw,
                            double pitch) {
    char text[192];
    if (turn) {
        std::snprintf(text, sizeof(text),
                      "Teleported to (%lld, %lld, %lld) facing yaw %lld pitch %lld",
                      static_cast<long long>(x), static_cast<long long>(y),
                      static_cast<long long>(z),
                      static_cast<long long>(wrap_degrees(yaw)),
                      static_cast<long long>(pitch));
    } else {
        std::snprintf(text, sizeof(text), "Teleported to (%lld, %lld, %lld)",
                      static_cast<long long>(x), static_cast<long long>(y),
                      static_cast<long long>(z));
    }
    return text;
}

} // namespace

// The hooks the driver installs once and the chat reads every frame. Declared in
// vk_scene_session.hpp so this TU's install and the session's step share the one object.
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
            const float limit = farlands::look::kMaxPitchDegrees;
            const float clamped = std::clamp(static_cast<float>(pitch), -limit, limit);
            world.camera->pitch = clamped * kDegreesToRadians;
        }
        return teleported_line(x, y, z, turn, yaw, pitch);
    };
    session.hooks.position = [world]() -> ChatAnswer {
        if (world.camera == nullptr) {
            return ChatAnswer{"There is no body to read in this run.", ChatLink{}};
        }
        // `command_coords`: the whole line is the copy, "- click to copy" says so.
        const std::string line = tp_line(*world.camera);
        ChatLink link;
        link.copy = line;
        return ChatAnswer{"You are at " + line + " - click to copy", link};
    };
    session.hooks.fly = [world](bool speed_given, double speed) -> std::string {
        if (world.camera == nullptr || (world.body == nullptr && world.free_fly == nullptr)) {
            return "not available in this run";
        }
        // `command_fly`: a bare /fly toggles; `/fly N` sets the speed to 10*N and only
        // enables flight when it was off -- it never toggles a flying camera back.
        // With a body, `fly_mode_` is the body's own state; the speed is the
        // camera's `fly_speed` either way, which is what the fly step reads.
        constexpr double kBaseFlySpeed = 10.0;
        const auto number = [](double v, int places) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.*f", places, v);
            return std::string(buf);
        };
        const auto flying = [&world]() {
            return world.body != nullptr ? world.body->fly_mode() : *world.free_fly;
        };
        const auto set_flying = [&world](bool on) {
            if (world.body != nullptr) {
                world.body->set_fly(on);
            } else {
                *world.free_fly = on;
            }
        };
        if (speed_given) {
            if (!std::isfinite(speed) || speed <= 0.0) {
                return "Speed must be a positive number.";
            }
            const double old = world.camera->fly_speed / kBaseFlySpeed;
            world.camera->fly_speed = static_cast<float>(kBaseFlySpeed * speed);
            if (!flying()) {
                set_flying(true);
                return "Flight enabled (speed: " + number(speed, 1) + "x)";
            }
            return "Fly speed set to " + number(speed, 1) + "x (was " +
                   number(old, 1) + "x)";
        }
        set_flying(!flying());
        return flying() ? "Flight enabled" : "Flight disabled";
    };
    session.hooks.summon = [world](const std::string& mob, int32_t amount) -> std::string {
        if (world.mobs == nullptr || world.camera == nullptr) return "not available in this run";
        // The player's feet, which `spawn_many` measures its rings from: the camera
        // sits 1.62 above them in first person, and third person moves the camera off the eye.
        const farlands::Vec3 feet = world.body != nullptr && world.body->spawned()
                                        ? world.body->position()
                                        : farlands::Vec3{world.camera->x,
                                                         world.camera->y - 1.62f, world.camera->z};
        if (world.world == nullptr) return "The world is not available in this run.";
        if (VoxelEngine::MobRegistry::get_instance().find(mob) == nullptr)
            return "No mob named '" + mob + "' in data/mobs.json";
        const int32_t placed = world.mobs->spawn_many(amount, mob, feet, &world.world->chunk_map());
        if (placed <= 0) return "No room around you for a " + mob + ".";
        if (placed < amount) {
            return "Summoned " + std::to_string(placed) + " " + mob + " (" +
                   std::to_string(amount - placed) + " had nowhere to stand)";
        }
        return "Summoned " + std::to_string(placed) + " " + mob;
    };
    session.hooks.paste = [world](const PasteAsk& ask) -> std::string {
        if (world.editor == nullptr || world.camera == nullptr) {
            return "Pasting needs a streamed world with an editor.";
        }
        if (ask.list) {
            const std::vector<std::string> names = paste_files();
            if (names.empty()) return "No block files in schematics/ or user://pastes/.";
            std::string text = "Block files:";
            for (const std::string& name : names) {
                text += "\n  - " + name;
            }
            return text;
        }
        if (ask.undo) return paste_undo(*world.editor);
        VoxelEngine::schematic::PasteOptions options;
        options.fluids = ask.fluids;
        options.write_air = ask.air;
        options.replace_solid = !ask.keep;
        PasteOutcome outcome;
        std::string error;
        if (!paste_into(*world.editor, *world.camera, ask.file, options, ask.dry_run, outcome,
                        error)) {
            return "Paste failed: " + error;
        }
        return outcome.preview + "\n" + outcome.result;
    };
    session.hooks.genstats = [world]() -> std::string {
        if (world.world == nullptr) return "Not available in this run.";
        const VoxelEngine::StreamTotals totals = world.world->totals();
        const VoxelEngine::StreamBacklog backlog = world.world->backlog();
        char line[256];
        std::snprintf(line, sizeof(line),
                      "%d chunks resident, %d surfaces, fill %.0f ms over %d chunks, %s; %.0f "
                      "ms elapsed",
                      totals.resident_chunks, totals.surfaces, totals.fill_ms,
                      totals.fill_chunks, totals.settled ? "settled" : "still filling",
                      totals.elapsed_ms);
        char queues[320];
        std::snprintf(queues, sizeof(queues),
                      "queues: installs %d, lighting %d, dirty-stage %d | mesh %d (+%d "
                      "immediate), reasons 0x%x | far regions %d (+%d done)\n"
                      "far draws %d, far sources %d, visible chunk instances %d",
                      backlog.pending_installs, backlog.pending_lighting,
                      backlog.pending_dirty_mesh, backlog.mesh_queue,
                      backlog.immediate_mesh_queue, backlog.pending_mesh_reasons,
                      backlog.far_regions, backlog.completed_far_regions,
                      backlog.active_far_regions, backlog.far_region_sources,
                      backlog.visible_chunk_instances);
        return std::string(line) + "\n" + queues;
    };
    session.hooks.genstats_reset = []() -> std::string {
        return "V1's timings are cumulative for the whole run, so there is nothing to reset.";
    };
    session.hooks.clear_mobs = [world]() -> std::string {
        if (world.mobs == nullptr) return "The mobs are not available in this run.";
        return chat_world::mobs_cleared(world.mobs->clear());
    };
    session.hooks.spikes = [world](bool on) -> std::string {
        return detail::spike_command(on, world.mobs != nullptr ? world.mobs->alive_count() : 0);
    };
    session.hooks.squish = [world](double amount) -> std::string {
        if (world.env == nullptr) return "The world is not available in this run.";
        // The shader's own radius and rise, which are `data/shaders.json`'s defaults.
        world.env->set_bend(amount, 256.0f, 1.0f);
        if (world.world != nullptr) world.world->set_world_bend(static_cast<float>(amount));
        return chat_world::squished(amount);
    };
    session.hooks.test_icons = []() -> std::string {
        std::string why;
        const int32_t written = chat_world::write_block_icons("userdata/icons", why);
        return written > 0 ? chat_world::icons_written(written, "user://icons/")
                           : chat_world::icons_failed(why);
    };
    session.hooks.time = [world](const std::string& form, bool speed, bool read_only,
                                 double multiplier) -> std::string {
        if (world.env == nullptr) return "The clock is not available in this run.";
        VoxelEngine::DayNightCycle& cycle = world.env->cycle();
        const double base = VoxelEngine::DayNightCycle::DEFAULT_DURATION;
        if (speed) {
            if (read_only) {
                return chat_world::time_speed(base / cycle.get_duration(), cycle.get_duration(),
                                              cycle.get_duration());
            }
            const double was = cycle.get_duration();
            cycle.set_duration(base / multiplier);
            return chat_world::time_speed(base / cycle.get_duration(), cycle.get_duration(), was);
        }
        // The named times, at the same fractions of the day.
        static const struct {
            const char* name;
            double at;
        } kForms[] = {{"dawn", 0.25}, {"day", 0.35},     {"noon", 0.5},
                      {"dusk", 0.75}, {"night", 0.85}, {"midnight", 0.0}};
        for (const auto& entry : kForms) {
            if (form == entry.name) {
                cycle.set_time(entry.at);
                return chat_world::time_set(form, cycle.get_time());
            }
        }
        return std::string("Usage: /time set dawn/day/noon/dusk/night/midnight | /time speed "
                           "[multiplier]");
    };
    session.hooks.locate_biome = [world](const std::string& name) -> ChatAnswer {
        // The generator is the one a run would stream with: same data/biomes.json.
        static VoxelEngine::ChunkGenerator generator = VoxelEngine::make_generator();
        VoxelEngine::BiomeType type;
        if (!VoxelEngine::biome_from_name(name.c_str(), type)) {
            return ChatAnswer{chat_world::biome_unknown(name), ChatLink{}};
        }
        const int32_t x = world.camera != nullptr ? static_cast<int32_t>(world.camera->x) : 0;
        const int32_t z = world.camera != nullptr ? static_cast<int32_t>(world.camera->z) : 0;
        const VoxelEngine::BiomeAnswer answer =
            VoxelEngine::nearest_biome(generator, name.c_str(), x, z, VoxelEngine::biome_search::kRadiusBlocks);
        if (!answer.found) {
            return ChatAnswer{answer.gave_up
                                  ? chat_world::biome_gave_up(name, answer.reached)
                                  : chat_world::biome_none(name,
                                                           VoxelEngine::biome_search::kRadiusBlocks),
                              ChatLink{}};
        }
        // The found line is the teleport link: the spot is the column and the surface height
        // the search reported, as `report_biome_search` posts it.
        ChatLink link;
        link.has_spot = true;
        link.spot_x = static_cast<float>(answer.x);
        link.spot_y = answer.height;
        link.spot_z = static_cast<float>(answer.z);
        return ChatAnswer{chat_world::biome_found(name, answer.x,
                                                  static_cast<int32_t>(answer.height),
                                                  answer.z),
                          link};
    };
    session.hooks.texture_pack = [world](bool clear, const std::string& pack) -> std::string {
        std::vector<std::string> folders;
        const bool listed = farlands::active_platform().list_directory("user://packs", folders);
        std::vector<std::string> names;
        for (const std::string& folder : folders) {
            const farlands::FileStat stat =
                farlands::active_platform().stat("user://packs/" + folder + "/pack.json");
            if (stat.exists && !stat.is_dir) names.push_back(folder);
        }
        if (clear) {
            set_texture_pack("");
            if (world.texture_reload != nullptr) *world.texture_reload = true;
            return chat_world::pack_cleared();
        }
        if (pack.empty()) {
            (void)listed;
            return chat_world::pack_list(names);
        }
        bool known = false;
        for (const std::string& name : names) {
            if (name == pack) known = true;
        }
        if (!known) return chat_world::pack_unknown(pack);
        set_texture_pack(pack);
        if (world.texture_reload != nullptr) *world.texture_reload = true;
        return chat_world::pack_active(pack);
    };
    session.hooks.up = [world](double rise) -> std::string {
        if (world.camera == nullptr) return "There is no body to rise in this run.";
        const float eye = world.camera->y;
        const float feet = eye - 1.62f + static_cast<float>(rise);
        if (world.body != nullptr && world.body->spawned()) {
            world.body->teleport(farlands::Vec3{world.camera->x, feet, world.camera->z});
        }
        world.camera->y = feet + 1.62f;
        if (world.editor == nullptr) return chat_world::risen(rise, 0, 0, 0, false);
        const int32_t cx = static_cast<int32_t>(std::floor(world.camera->x));
        const int32_t cy = static_cast<int32_t>(std::floor(feet)) - 1;
        const int32_t cz = static_cast<int32_t>(std::floor(world.camera->z));
        bool placed = false;
        if (world.editor->query_block(cx, cy, cz) == VoxelEngine::BlockIDs::AIR) {
            const VoxelEngine::BlockID glass =
                VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name("glass");
            if (glass != VoxelEngine::BlockIDs::AIR) {
                world.editor->place_block(cx, cy, cz, glass);
                placed = true;
            }
        }
        return chat_world::risen(rise, cx, cy, cz, placed);
    };
    hud.chat().set_hooks(&session.hooks);
    // The Tools page's two spawn rows run the chat's own `/summon`, so a press and a command
    // place the same body at the same feet.
    tools_screen().set_summon(session.hooks.summon);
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

} // namespace detail
} // namespace vk1
