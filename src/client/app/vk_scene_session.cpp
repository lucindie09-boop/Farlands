// The frame loop's small transfer jobs. See vk_scene_session.hpp.

#include "src/client/app/vk_scene_session.hpp"
#include "src/client/app/vk_scene_setup.hpp"

#include "src/client/player/vk_look.hpp"
#include "src/client/ui/vk_chat.hpp"
#include "src/client/ui/vk_chat_world.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/app/vk_hud.hpp"
#include "src/client/makers/vk_liquid.hpp"
#include "src/client/platform/vk_monitor.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/render/vk_scene_stats.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/app/vk_scene_pages.hpp"
#include "src/client/app/vk_scene_report.hpp"
#include "src/client/base/vk_texture_sources.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/platform.hpp"
#include "core/shard_lock.hpp"

#include "src/client/render/vk_stream.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include "ui/debug_readout.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/base/vk_options.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/base/vk_window.hpp"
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
                  bool title_up, bool no_capture) {
    update_capture(window,
                   !no_capture && body != nullptr && !free_fly && !title_up,
                   hud.screen_open());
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

void maybe_kill_first(MobSim& mobs, ItemDrops& drops, bool wanted) {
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

namespace {

// Godot's F3 cadence (`debug_screen_internal.hpp`): the readout is recomposed 20 times a
// second and every row is published in one snapshot, so no two rows change at different
// intervals. The frame rate, frame time and GPU time are one-second averages (`kFpsWindow`),
// and the first frame after opening seeds them so the panel is never blank.
struct DebugReadoutPace {
    bool open_before = false;
    double readout_timer = 0.0;
    double window_seconds = 0.0;
    int32_t window_frames = 0;
    double window_frame_ms = 0.0;
    double window_gpu_ms = 0.0;
    int32_t window_gpu_samples = 0;
    double window_cpu_ms = 0.0;
    int32_t window_cpu_samples = 0;
    double window_gpu_wait_ms = 0.0;
    int32_t window_gpu_wait_samples = 0;
    double fps = 0.0;
    double frame_ms = 0.0;
    double gpu_ms = 0.0;
    double cpu_ms = -1.0;
    double gpu_wait_ms = -1.0;
    // Speed: the last published position and the wall clock of that publish.
    farlands::Vec3 speed_from{};
    std::chrono::steady_clock::time_point speed_at{};
    bool speed_seeded = false;
    double speed_bps = -1.0;
    // Biome: resampled only when the published position crosses into another column.
    int32_t biome_x = 0x7FFFFFFF;
    int32_t biome_z = 0x7FFFFFFF;
    std::string biome_name;
};

constexpr double kDebugReadoutInterval = 1.0 / 20.0;
constexpr double kDebugFpsWindow = 1.0;

} // namespace

void feed_debug(Hud& hud, const Camera& camera, const Context* context, int32_t render_distance,
                double frame_ms, double gpu_ms, double cpu_ms, double gpu_wait_ms,
                int32_t entities, StreamedWorld* streamed, double day_time) {
    // The machine and adapter facts: read once, because none can change while the run lasts
    // (`debug_screen_sections.cpp::build_specs_lines`).
    static const std::string cpu_name = [] {
        std::string name;
        return farlands::platform_cpu_name(name) ? name : std::string("unknown");
    }();
    static const int32_t cpu_cores = static_cast<int32_t>(std::thread::hardware_concurrency());
    static const std::string gpu_name = context != nullptr ? context->device_name() : std::string();
    static const std::string gpu_vendor =
        context != nullptr ? context->device_vendor() : std::string();
    static const double ram_total_mb = [] {
        std::uint64_t bytes = 0;
        if (!farlands::platform_physical_memory_bytes(bytes) || bytes == 0) {
            return 0.0;
        }
        return static_cast<double>(bytes) / (1024.0 * 1024.0);
    }();
    static const std::string ram_spec = [] {
        farlands::RamSummary ram;
        if (!farlands::platform_memory_spec(ram)) {
            return std::string();
        }
        return farlands::format_memory_spec(ram);
    }();

    // Only while the panel is up: the game's screen runs `_process` only while open, and the
    // Windows GPU counters open a PDH query a run with F3 closed should not pay.
    static DebugReadoutPace pace;
    if (!hud.debug_open()) {
        pace = DebugReadoutPace{};
        return;
    }

    const double dt = frame_ms > 0.0 ? frame_ms / 1000.0 : 0.0;
    if (!pace.open_before) {
        // Opening: seed from the corner counter and this frame, the way the game opens on the
        // engine's rolling average; the first one-second window replaces them.
        pace.open_before = true;
        const int32_t corner = hud.fps();
        pace.fps = corner > 0 ? static_cast<double>(corner)
                              : (frame_ms > 0.0 ? 1000.0 / frame_ms : 0.0);
        pace.frame_ms = frame_ms;
        pace.gpu_ms = gpu_ms > 0.0 ? gpu_ms : 0.0;
        pace.cpu_ms = cpu_ms;
        pace.gpu_wait_ms = gpu_wait_ms;
        pace.readout_timer = kDebugReadoutInterval;
    }

    // The one-second window the frame rate and the two frame times are averaged over.
    if (dt > 0.0) {
        pace.window_seconds += dt;
        ++pace.window_frames;
        pace.window_frame_ms += frame_ms;
        if (gpu_ms > 0.0) {
            pace.window_gpu_ms += gpu_ms;
            ++pace.window_gpu_samples;
        }
        // The CPU half is a wall-clock measure of the frame's own work, so it
        // is always there to average; a negative reading (no measurement yet)
        // is skipped rather than averaged in as zero.
        if (cpu_ms >= 0.0) {
            pace.window_cpu_ms += cpu_ms;
            ++pace.window_cpu_samples;
        }
        if (gpu_wait_ms >= 0.0) {
            pace.window_gpu_wait_ms += gpu_wait_ms;
            ++pace.window_gpu_wait_samples;
        }
        if (pace.window_seconds >= kDebugFpsWindow) {
            pace.fps = static_cast<double>(pace.window_frames) / pace.window_seconds;
            pace.frame_ms = pace.window_frame_ms / static_cast<double>(pace.window_frames);
            pace.gpu_ms = pace.window_gpu_samples > 0
                              ? pace.window_gpu_ms / static_cast<double>(pace.window_gpu_samples)
                              : 0.0;
            pace.cpu_ms = pace.window_cpu_samples > 0
                              ? pace.window_cpu_ms / static_cast<double>(pace.window_cpu_samples)
                              : -1.0;
            pace.gpu_wait_ms = pace.window_gpu_wait_samples > 0
                                   ? pace.window_gpu_wait_ms /
                                         static_cast<double>(pace.window_gpu_wait_samples)
                                   : -1.0;
            pace.window_seconds = 0.0;
            pace.window_frames = 0;
            pace.window_frame_ms = 0.0;
            pace.window_gpu_ms = 0.0;
            pace.window_gpu_samples = 0;
            pace.window_cpu_ms = 0.0;
            pace.window_cpu_samples = 0;
            pace.window_gpu_wait_ms = 0.0;
            pace.window_gpu_wait_samples = 0;
        }
        pace.readout_timer += dt;
    }
    if (pace.readout_timer < kDebugReadoutInterval) {
        return;  // Hold the last snapshot: every row changes in the same frame.
    }
    pace.readout_timer = std::max(pace.readout_timer - kDebugReadoutInterval, 0.0);

    Hud::DebugReadings readings;
    readings.fps = static_cast<int32_t>(std::llround(pace.fps));
    readings.frame_ms = pace.frame_ms;
    readings.gpu_ms = pace.gpu_ms;
    readings.cpu_time_ms = pace.cpu_ms;
    readings.gpu_wait_ms = pace.gpu_wait_ms;
    readings.x = camera.x;
    readings.y = camera.y;
    readings.z = camera.z;
    readings.render_distance = render_distance;
    readings.entities = entities;
    readings.version = "0.1";
    readings.cpu_name = cpu_name;
    readings.cpu_cores = cpu_cores;
    readings.gpu_name = gpu_name;
    readings.gpu_vendor = gpu_vendor;
    readings.ram_total_mb = ram_total_mb;
    readings.ram_spec = ram_spec;

    // The body's speed is the camera's own travel over the wall clock between two publishes;
    // the clock is the cycle's `day_time` as HH:MM; the biome is resampled only when the
    // column changes, because one sample is a whole column's climate work.
    const auto now_t = std::chrono::steady_clock::now();
    const farlands::Vec3 at{camera.x, camera.y, camera.z};
    if (pace.speed_seeded) {
        const double elapsed =
            std::chrono::duration<double>(now_t - pace.speed_at).count();
        if (elapsed > 0.0) {
            const float dx = at.x - pace.speed_from.x;
            const float dy = at.y - pace.speed_from.y;
            const float dz = at.z - pace.speed_from.z;
            pace.speed_bps = std::sqrt(dx * dx + dy * dy + dz * dz) / elapsed;
        }
    }
    pace.speed_from = at;
    pace.speed_at = now_t;
    pace.speed_seeded = true;
    readings.speed_bps = pace.speed_bps;

    const int32_t minutes = farlands::ui::debug_readout::minutes_of_day(day_time);
    if (minutes >= 0) {
        char clock[8];
        std::snprintf(clock, sizeof clock, "%02d:%02d", minutes / 60, minutes % 60);
        readings.time = clock;
    }
    if (streamed != nullptr) {
        const int32_t bx = static_cast<int32_t>(std::floor(at.x));
        const int32_t bz = static_cast<int32_t>(std::floor(at.z));
        if (bx != pace.biome_x || bz != pace.biome_z) {
            pace.biome_x = bx;
            pace.biome_z = bz;
            pace.biome_name = streamed->biome_name_at(bx, bz);
        }
        readings.biome = pace.biome_name;
    }
    double proc_percent = -1.0;
    double mem_mb = -1.0;
    shared_process_monitor().read(proc_percent, mem_mb);
    readings.cpu_percent = proc_percent;
    readings.mem_mb = mem_mb;
    readings.mem_total_mb = ram_total_mb;
    double gpu_percent = -1.0;
    shared_process_monitor().read_gpu(gpu_percent);
    readings.gpu_percent = gpu_percent;
    if (context != nullptr) {
        double used_mb = -1.0;
        double budget_mb = -1.0;
        if (context->device_memory_budget_mb(used_mb, budget_mb)) {
            readings.vram_used_mb = used_mb;
            readings.vram_total_mb = budget_mb;
        }
    }
    hud.set_debug_readings(readings);
}

void feed_pages(Hud& hud, const MobSim& mobs, const Camera& camera, double frame_ms, double gpu_ms,
                int32_t draws, StreamedWorld* streamed, double seconds, Environment& env,
                int32_t held_block, const std::vector<GpuPassTime>& gpu_passes) {
    // Both debug pages, from what this frame already counted (`src/client/render/vk_scene_pages.cpp`).
    fill_debug_pages(hud, mobs, camera, frame_ms, gpu_ms, draws, streamed, gpu_passes);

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

} // namespace detail
} // namespace vk1
