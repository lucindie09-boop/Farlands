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
#include "tools/vk/vk_monitor.hpp"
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

#include <chrono>
#include <cmath>

#include "ui/debug_readout.hpp"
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
    // A filled bucket or a swap: the item table names it. A fill carries the id its source
    // check resolved and takes the game's own swap (`apply_bucket_fill` -- a stack gives one
    // back, a single bucket becomes the filled one); a swap is only a name until here.
    if (scripts.edit != nullptr && scripts.edit->filled && scripts.inventory != nullptr) {
        if (scripts.edit->filled_item_id != 0) {
            apply_bucket_fill(*scripts.inventory,
                              static_cast<VoxelEngine::BlockID>(scripts.edit->filled_item_id));
            std::printf("[v1] fill: %s in hand\n", scripts.edit->filled_item.c_str());
        } else {
            const VoxelEngine::BlockID item =
                VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(
                    scripts.edit->filled_item.c_str());
            if (item != VoxelEngine::BlockIDs::AIR) {
                // `PlayerController::swap_held_item`'s `item_swapped` signal: the hotbar
                // takes the slot's change quietly and the hand swaps without the equip
                // (`Hotbar::state_swap_slot_`, `Viewmodel::instant_swap_slot_`).
                const int32_t slot = scripts.inventory->get_selected_slot();
                // `swap_held_item` keeps the stack's count; a slot never holds a count of 0.
                const int32_t have = scripts.inventory->get_hotbar_slot(slot).count;
                scripts.inventory->set_hotbar_slot(slot, item, have > 0 ? have : 1);
                if (scripts.hud != nullptr) {
                    scripts.hud->note_slot_swap(slot, static_cast<int32_t>(item));
                }
                std::printf("[v1] fill: %s in hand\n", scripts.edit->filled_item.c_str());
            } else {
                std::printf("[v1] fill: %s is not in data/items.json\n",
                            scripts.edit->filled_item.c_str());
            }
        }
        std::fflush(stdout);
        scripts.edit->filled = false;
        scripts.edit->filled_item_id = 0;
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
                int32_t render_distance, double frame_ms, double gpu_ms, int32_t draws,
                StreamedWorld* streamed, double day_time) {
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

    // The rows the game feeds and V1's did not (`debug_screen_readings.cpp`): the body's
    // speed is the camera's own travel over the wall clock, two samples a reading; the
    // clock is the cycle's `day_time` as HH:MM; the biome is resampled only when the
    // column changes, because one sample is a whole column's climate work.
    static farlands::Vec3 speed_from{};
    static std::chrono::steady_clock::time_point speed_from_t{};
    static bool speed_seeded = false;
    const auto now_t = std::chrono::steady_clock::now();
    const double elapsed =
        std::chrono::duration<double>(now_t - speed_from_t).count();
    const farlands::Vec3 at{camera.x, camera.y, camera.z};
    if (speed_seeded && elapsed > 0.0) {
        const float dx = at.x - speed_from.x;
        const float dy = at.y - speed_from.y;
        const float dz = at.z - speed_from.z;
        readings.speed_bps =
            std::sqrt(dx * dx + dy * dy + dz * dz) / elapsed;
    }
    speed_from = at;
    speed_from_t = now_t;
    speed_seeded = true;

    const int32_t minutes = farlands::ui::debug_readout::minutes_of_day(day_time);
    if (minutes >= 0) {
        char clock[8];
        std::snprintf(clock, sizeof clock, "%02d:%02d", minutes / 60, minutes % 60);
        readings.time = clock;
    }
    if (streamed != nullptr) {
        static int32_t biome_x = 0x7FFFFFFF;
        static int32_t biome_z = 0x7FFFFFFF;
        static std::string biome_name;
        const int32_t bx = static_cast<int32_t>(std::floor(at.x));
        const int32_t bz = static_cast<int32_t>(std::floor(at.z));
        if (bx != biome_x || bz != biome_z) {
            biome_x = bx;
            biome_z = bz;
            biome_name = streamed->biome_name_at(bx, bz);
        }
        readings.biome = biome_name;
        readings.seed = streamed->world_seed();
        readings.workers = streamed->worker_count();
    }
    double proc_percent = -1.0;
    double mem_mb = -1.0;
    shared_process_monitor().read(proc_percent, mem_mb);
    readings.cpu_percent = proc_percent;
    readings.mem_mb = mem_mb;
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

    // The held item's own glow, out of the table: a torch in the hand lights the ground the
    // way a carried one does, at the game's 8-block reach. The id is the selected hotbar
    // slot's, which can name an item as easily as a block -- an item's light comes from the
    // item table, a block's from `light_level`, and an item id must never reach `get_block`.
    float held_light = 0.0f;
    farlands::Color held_colour{1.0f, 0.85f, 0.6f, 1.0f};
    if (held_block > 0) {
        const VoxelEngine::BlockID held_id = static_cast<VoxelEngine::BlockID>(held_block);
        const VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
        if (const VoxelEngine::ItemLight* item_light = items.get_item_light(held_id);
            item_light != nullptr && item_light->level > 0) {
            held_light = static_cast<float>(item_light->level) / 15.0f;
            held_colour = farlands::Color{item_light->r, item_light->g, item_light->b, 1.0f};
        } else if (!items.is_item(held_id)) {
            const VoxelEngine::BlockType& block =
                VoxelEngine::BlockRegistry::get_instance().get_block(held_id);
            held_light = static_cast<float>(block.light_level) / 15.0f;
        }
    }
    env.set_held_light(held_colour, held_light, 8.0f);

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
