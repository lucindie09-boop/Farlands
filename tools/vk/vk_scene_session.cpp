// The frame loop's small transfer jobs. See vk_scene_session.hpp.

#include "tools/vk/vk_scene_session.hpp"
#include "tools/vk/vk_scene_setup.hpp"

#include "tools/vk/vk_look.hpp"
#include "tools/vk/vk_chat.hpp"
#include "tools/vk/vk_chat_world.hpp"
#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_hud.hpp"
#include "tools/vk/vk_liquid.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_paste.hpp"
#include "tools/vk/vk_scene_pages.hpp"
#include "tools/vk/vk_scene_report.hpp"
#include "tools/vk/vk_texture_sources.hpp"
#include "tools/vk/vk_worldgen.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/platform.hpp"
#include "core/shard_lock.hpp"

#include "tools/vk/vk_stream.hpp"

#include <cmath>

#include "worldgen/biome_search_config.hpp"
#include "tools/vk/vk_mobs.hpp"
#include "tools/vk/vk_player.hpp"
#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_paste.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_worldgen.hpp"
#include "tools/vk/vk_window.hpp"
#include "world/block_editor.hpp"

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

void start_body_skin(SceneResources& resources, const Options& options) {
    resources.third_person.load_skin(options.skin);
    if (options.skin_preview) {
        resources.passes.hud().set_skin_face(resources.third_person.skin_face());
    }
}

void apply_setup_edits(Hud& hud, const Options& options) {
    // `--menu-page n` first: a page switch resets the selection and the scroll a shot asks for.
    for (int32_t page = 0; page < options.menu_page; ++page) hud.menu().next_page(1);
    // `--menu-hover n`, `--menu-scroll px` and `--menu-select n`: the state a shot asks for.
    hud.menu().set_hover_pin(options.menu_hover);
    hud.menu().apply_shot_setup(options.menu_scroll, options.menu_select, options.menu_shader);
    // `--code <text>`: a share code applied by the page's own import path.
    if (!options.share_code.empty()) hud.menu().import_share_code(options.share_code);
    // `--set key=value`: the rows a script wants, set through the menu's own path.
    for (const Options::SettingEdit& edit : options.settings) {
        if (!edit.text.empty()) {
            hud.menu().set_value_from_text(edit.key.c_str(), edit.text);
        } else {
            hud.menu().set_number(edit.key.c_str(), edit.value);
        }
    }
}

void maybe_respawn(PlayerBody& body, Hud& hud) {
    if (!body.dead() || !hud.take_respawn_requested()) return;
    body.respawn();
    hud.set_dead(false);
}

void toggle_camera_view(Camera& camera) {
    cycle_third_person(camera);
    std::printf("[v1] camera: %s\n",
                camera.third_person_view != 0 ? "third person, up to 4 blocks back"
                                             : "first person");
    std::fflush(stdout);
}

void step_capture(Window& window, const Hud& hud, const PlayerBody* body, bool free_fly,
                  bool title_up) {
    update_capture(window, body != nullptr && !free_fly && !title_up, hud.screen_open());
}

FrameScripts make_frame_scripts(const Options& options, PasteScript& paste, bool* texture_reload,
                                VoxelEngine::BlockEditor* editor, Camera& camera,
                                StreamedWorld* world, PlayerBody* body, Hud& hud,
                                VoxelEngine::Inventory& inventory, EditInput& edit,
                                TextureArray& textures, Context& context, Window& window) {
    FrameScripts scripts;
    scripts.window = &window;
    scripts.paste = &paste;
    scripts.chat_pending = !options.chat_lines.empty() && options.chat_after > 0;
    scripts.texture_reload = texture_reload;
    scripts.options = &options;
    scripts.editor = editor;
    scripts.camera = &camera;
    scripts.world = world;
    scripts.body = body;
    scripts.hud = &hud;
    scripts.inventory = &inventory;
    scripts.edit = &edit;
    scripts.textures = &textures;
    scripts.context = &context;
    return scripts;
}

void step_world_scripts(FrameScripts& scripts, uint32_t frame) {
    // `--resize-after`: maximizing's swapchain rebuild, at the frame the run names.
    if (scripts.window != nullptr && scripts.options != nullptr && !scripts.resized &&
        scripts.options->resize_after > 0 &&
        static_cast<int32_t>(frame) >= scripts.options->resize_after) {
        scripts.resized = true;
        scripts.window->set_size(1600, 900);
        std::printf("[v1] window: asked for 1600x900 at frame %u\n", frame);
        std::fflush(stdout);
    }
    if (scripts.editor == nullptr || scripts.camera == nullptr) return;
    if (scripts.paste != nullptr && scripts.paste->active()) {
        scripts.paste->step(*scripts.editor, *scripts.camera);
    }
    if (scripts.options != nullptr && scripts.options->fill_demo && !scripts.fill_demo_done &&
        frame >= 30 && scripts.world != nullptr && scripts.world->totals().settled) {
        scripts.fill_demo_done = true;
        run_fill_demo(*scripts.editor, *scripts.camera, *scripts.inventory);
    }
    if (scripts.chat_pending && scripts.options != nullptr && scripts.hud != nullptr &&
        scripts.inventory != nullptr &&
        static_cast<int32_t>(frame) >= scripts.options->chat_after &&
        (scripts.body == nullptr || scripts.body->spawned())) {
        scripts.chat_pending = false;
        run_chat_script(*scripts.hud, *scripts.inventory, scripts.options->chat_lines);
    }
    // A filled bucket: the item table names it, and the empty bucket's slot holds it.
    if (scripts.edit != nullptr && scripts.edit->filled && scripts.inventory != nullptr) {
        const VoxelEngine::BlockID item =
            VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(
                scripts.edit->filled_item.c_str());
        if (item != VoxelEngine::BlockIDs::AIR) {
            scripts.inventory->set_hotbar_slot(scripts.inventory->get_selected_slot(), item, 1);
            std::printf("[v1] fill: %s in hand\n", scripts.edit->filled_item.c_str());
        } else {
            std::printf("[v1] fill: %s is not in data/items.json\n",
                        scripts.edit->filled_item.c_str());
        }
        std::fflush(stdout);
        scripts.edit->filled = false;
    }
}

void step_frame_scripts(FrameScripts& scripts) {
    if (scripts.texture_reload == nullptr || !*scripts.texture_reload) return;
    *scripts.texture_reload = false;
    if (scripts.textures->reload(*scripts.context)) {
        std::printf("[v1] textures: the array was loaded again from the active pack\n");
    } else {
        std::printf("[v1] textures: the reload failed; the old array stays\n");
    }
    std::fflush(stdout);
}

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
            // One speed pair (24 and 120); a number the run cannot honour is said, not ignored.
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
        const StreamTotals totals = world.world->totals();
        char line[256];
        std::snprintf(line, sizeof(line),
                      "%d chunks resident, %d surfaces, fill %.0f ms over %d chunks, %s; %.0f "
                      "ms elapsed",
                      totals.resident_chunks, totals.surfaces, totals.fill_ms,
                      totals.fill_chunks, totals.settled ? "settled" : "still filling",
                      totals.elapsed_ms);
        return line;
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
        const int32_t written = chat_world::write_block_icons("user/icons", why);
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
        // The game's own names, at the same fractions of the day.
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
    session.hooks.locate_biome = [world](const std::string& name) -> std::string {
        // The generator is the one a run would stream with: same data/biomes.json.
        static VoxelEngine::ChunkGenerator generator = make_generator();
        VoxelEngine::BiomeType type;
        if (!VoxelEngine::biome_from_name(name.c_str(), type)) {
            return chat_world::biome_unknown(name);
        }
        const int32_t x = world.camera != nullptr ? static_cast<int32_t>(world.camera->x) : 0;
        const int32_t z = world.camera != nullptr ? static_cast<int32_t>(world.camera->z) : 0;
        const BiomeAnswer answer =
            nearest_biome(generator, name.c_str(), x, z, VoxelEngine::biome_search::kRadiusBlocks);
        if (!answer.found) {
            return chat_world::biome_none(name, VoxelEngine::biome_search::kRadiusBlocks);
        }
        return chat_world::biome_found(name, answer.x, answer.z, answer.distance);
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

void feed_pages(Hud& hud, const Mobs& mobs, const Camera& camera, double frame_ms, double gpu_ms,
                int32_t draws, StreamedWorld* streamed, double seconds, Environment& env,
                int32_t held_block) {
    // Both debug pages, from what this frame already counted (`tools/vk/vk_scene_pages.cpp`).
    fill_debug_pages(hud, mobs, camera, frame_ms, gpu_ms, draws, streamed);

    // The carried torches reach the world's light: the four nearest, as the chunk shader takes
    // them, so a torch in a body's offhand throws a pool on the ground.
    VoxelEngine::EntityLight lights[VoxelEngine::kMaxEntityLights];
    const int32_t light_count = mobs.carried_lights(farlands::Vec3{camera.x, camera.y, camera.z},
                                                    lights, VoxelEngine::kMaxEntityLights);
    env.set_entity_lights(lights, light_count);

    // The held block's own glow, out of the table: a torch in the hand lights the ground the
    // way a carried one does, at the game's 8-block reach.
    float held_light = 0.0f;
    if (held_block > 0) {
        const VoxelEngine::BlockType& block = VoxelEngine::BlockRegistry::get_instance().get_block(
            static_cast<VoxelEngine::BlockID>(held_block));
        held_light = static_cast<float>(block.light_level) / 15.0f;
    }
    env.set_held_light(farlands::Color{1.0f, 0.85f, 0.6f, 1.0f}, held_light, 8.0f);

    // The spike logger's frame sample: the run's own frame time and the crowd's split.
    spike_note_frame(frame_ms, seconds, mobs.alive_count(), mobs.asleep_count());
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
