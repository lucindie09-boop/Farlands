// The frame's environment step and the streamed world's per-frame tick. The hand's own
// step and the pose clone's keys live in `vk_scene_hand_update.cpp`; see the header.

#include "src/client/app/vk_scene_hand.hpp"

#include "core/chunk_map.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"

#include "src/client/makers/vk_block_tools.hpp"
#include "src/client/render/vk_clouds.hpp"
#include "src/client/ui/vk_crosshair_target.hpp"
#include "src/client/app/vk_debug_marks.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/app/vk_frame_passes.hpp"
#include "src/client/app/vk_hud.hpp"
#include "engine/item_drops.hpp"
#include "src/client/ui/vk_launcher.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/base/vk_options.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/player/vk_player_body.hpp"
#include "src/client/render/vk_pond.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/app/vk_scene_session.hpp"
#include "src/client/app/vk_scene_setup.hpp"
#include "src/client/app/vk_scene_title.hpp"
#include "src/client/render/vk_stream.hpp"
#include "src/client/player/vk_viewmodel.hpp"
#include "src/client/base/vk_window.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The breath row's own evidence: the bar has a picture and the health row prints its hits,
// but nothing ever said the air ticks moved. Transitions only -- a drain start, the empty
// mark, the refill -- because the sim ticks breath at 20 Hz and a line a tick is a flood.
void note_air(const PlayerBody* body) {
    static int32_t last = -1;
    if (body == nullptr) {
        last = -1;
        return;
    }
    const int32_t air = body->air_ticks();
    const int32_t max = body->max_air();
    if (air == last) return;
    if (last == max && air < max) {
        std::printf("[v1] air: breath starts draining, %d of %d ticks\n", air, max);
    } else if (air == 0 && last > 0) {
        std::printf("[v1] air: out of breath\n");
    } else if (air == max && last >= 0 && last < max) {
        std::printf("[v1] air: breath refilled\n");
    }
    last = air;
    std::fflush(stdout);
}

} // namespace

void attach_hand(FramePasses& passes, SceneResources& resources, Context&) {
    passes.viewmodel = &resources.viewmodel;
    // The HUD reads the pose adjuster's keys and draws its line, so it needs the same object.
    passes.hud->set_viewmodel(&resources.viewmodel);
    passes.chips = &resources.chips;
    passes.third_person = &resources.third_person;
    passes.skins = &resources.skins;
}

void update_frame_environment(Environment& env, EnvironmentBuffer& buffer, CloudPass& clouds,
                               double dt, const Camera& camera, const PlayerBody* body,
                               bool free_fly, const VoxelEngine::Inventory& inventory,
                               Launcher* launcher, const float view_projection[16]) {
    // The environment for this frame: the eye is the camera, which is the body's eye when
    // the body drives.
    //
    // The player's own glow, the held item's light claim: the default warm light at level
    // 12, and a held item with a "light" entry -- the torch -- claims the level and colour
    // until it is put away. There is no toggle row, so the claim is the whole rule and
    // putting the item away restores the default on its own.
    const VoxelEngine::ItemLight* held_light =
        VoxelEngine::ItemRegistry::get_instance().get_item_light(
            inventory.get_selected_block());
    int32_t player_level = VoxelEngine::PlayerLight::DEFAULT_LEVEL;
    farlands::Color player_colour = VoxelEngine::PlayerLight::default_color();
    if (held_light != nullptr && held_light->level > 0) {
        player_level = held_light->level;
        player_colour = farlands::Color{held_light->r, held_light->g, held_light->b, 1.0f};
    }
    env.set_player_light(true, player_level, player_colour);
    // Where the glow hangs is the body's feet -- the sim's position, not the eye's -- and
    // the camera's when there is no body or the fly rig has it.
    env.set_player_position(body != nullptr && !free_fly
                                ? body->render_position()
                                : farlands::Vec3{camera.x, camera.y, camera.z});
    env.update(dt, farlands::Vec3{camera.x, camera.y, camera.z});
    // The matrix the chunk and water shaders project with, in the same upload as the
    // frame's light and fog: one write a frame instead of 64 push-constant bytes a draw.
    env.set_view_projection(view_projection);
    buffer.update(env.frame());
    clouds.update_environment(env.frame());
    // The title's accent bar mixes the same warmth the held items are lit by, at the
    // title's own 0.35 mix, fed while the title is up.
    if (launcher != nullptr && launcher->active()) {
        const auto warmth = env.cycle().get_sun_color_neutral();
        launcher->set_sky_warmth(warmth.r, warmth.g, warmth.b);
    }
}

void streamed_world_tick(StreamedTick& t, AimResult& aim) {
    if (t.hud == nullptr || t.window == nullptr || t.edit_input == nullptr) return;
    // G's edge is tracked every frame, not only while the edit block runs: a press that
    // lands while a screen owns the keyboard must not read as a new one when the screen
    // closes.
    const bool goblin_down =
        t.window->key_down(Key::kG) || t.hud->input().virtual_key_down(Key::kG);
    const bool goblin_pressed = goblin_down && !t.edit_input->goblin_key_down;
    t.edit_input->goblin_key_down = goblin_down;
    // The drop request is one-shot: it is consumed on this frame whether or not a world is
    // up to catch it.
    const auto drop = t.hud->take_drop_request();
    // Aiming and editing through the shared editor: `raycast_from_ray` and `place_block`.
    if (t.world != nullptr && t.options != nullptr && t.options->edit && !t.title_up) {
        // A screen owns the world's input this frame: handed to the edit path as a flag so
        // its own buttons, use and punch all stand down.
        t.edit_input->ui_open = t.hud->screen_open();
        aim = edit_frame(t.hud->input(), t.world->block_editor(), *t.inventory, *t.camera,
                         t.held_block, t.body, t.options->player_demo, t.now, *t.edit_input,
                         t.mobs);
        if (t.edit_input->table_used) t.hud->open_table();  // a press uses a table
        if (t.edit_input->campfire_used) {
            t.hud->open_campfire(t.edit_input->campfire_x, t.edit_input->campfire_y,
                                 t.edit_input->campfire_z);
        }
        if (t.edit_input->wand_menu_toggle) t.hud->toggle_wand_menu();
        // Putting the wand away puts its menu and its ghost away too: the menu is the
        // tool's, and a plan left behind would look like a pending paste.
        if (t.hud->wand_menu_open() && !t.edit_input->wand_held) {
            t.hud->close_wand_menu();
            wand_tool().cancel();
        }
        // G is the goblin tool's key: not an F3 combo, gated on the world being driven --
        // no screen up -- and it drops the body in the cell the crosshair would place a
        // block in, feet on the face's own level.
        if (goblin_pressed && aim.hit && !t.hud->screen_open() && t.mobs != nullptr) {
            const farlands::Vec3 cell = aim.place_position;
            t.mobs->spawn_at("goblin",
                             farlands::Vec3{cell.x + 0.5f, cell.y, cell.z + 0.5f});
        }
    }
    if (aim.hit) vk1::update_crosshair_target(aim.block_id);
    if (t.world == nullptr || t.camera == nullptr || t.inventory == nullptr) {
        return;
    }
    // The world's own tick, for this frame, at this camera position.
    t.world->tick(*t.camera, t.dt);
    // Every campfire burns and cooks on this tick, lit state written back to the
    // block it stands in.
    t.hud->tick_campfires(static_cast<float>(t.dt), t.world->block_editor());
    note_air(t.body);
    if (t.scripts != nullptr) step_world_scripts(*t.scripts, t.frame);
    // The drops, after the world has moved: their own resolver and solver, and the map
    // their eased cell light is read from.
    if (t.drops != nullptr) {
        t.drops->set_light_map(&t.world->chunk_map());
        t.drops->step(t.world->collision_resolver(), t.dt);
        // A pile underfoot goes into the pack, from a reach measured from the player's
        // FEET, not the camera: the eye sits 1.62 up, and in third person the camera is
        // metres behind the body, so a camera-space reach collected piles beside the lens
        // and missed the ones at the feet.
        const farlands::Vec3 feet =
            t.body != nullptr
                ? t.body->render_position()
                : farlands::Vec3{t.camera->x, t.camera->y - 1.62f, t.camera->z};
        t.drops->take_near(feet, *t.inventory);
    }
    // A mob on the sim's own body and numbers, decided once a 20 Hz tick. The route planner
    // shares the world's worker pool, handed over each frame the way the world hands it to
    // its own users.
    if (t.mobs != nullptr && t.options != nullptr && t.drops != nullptr) {
        t.mobs->set_thread_pool(t.world->thread_pool());
        t.mobs->drive(t.world->chunk_map(), t.world->collision_resolver(),
                      farlands::Vec3{t.camera->x, t.camera->y, t.camera->z},
                      t.options->mob_walk, t.dt, t.world->totals().settled, t.options->mob,
                      t.body, *t.drops);
    }
    // The debug overlays, when the run asked: the chunk lattice and the body boxes. The
    // flags are the HUD's, so F3+B / F3+H toggle them at runtime.
    if (t.overlay != nullptr && t.mobs != nullptr) {
        draw_debug_marks(*t.overlay, *t.camera, *t.mobs, t.hud->debug_marks_borders(),
                         t.hud->debug_marks_hitboxes(), t.paste);
    }
    // The pond, once the fill has settled (src/client/render/vk_pond.hpp).
    if (t.options != nullptr && t.world->totals().settled && t.pond_done != nullptr) {
        pour_once(t.world->block_editor(), t.world->chunk_map(), *t.camera, t.options->pond,
                  t.options->cam_fields > 0, *t.pond_done);
    }
    const VoxelEngine::StreamTotals totals = t.world->totals();
    if (t.bounds != nullptr) {
        t.bounds->columns = t.world->render_distance() * 2 + 1;
        t.bounds->chunks = totals.resident_chunks;
        t.bounds->surfaces = totals.surfaces;
    }
    if (t.boot_phase != nullptr) {
        report_boot_phase(t.hud->launcher(), totals, *t.boot_phase);
    }
    // A dropped stack leaves the eye along the look ray, at a hand's throw -- and the throw
    // PUNCHES: the same full-strength swing a hit makes, not the weaker place stroke.
    if (drop.any) {
        if (t.viewmodel != nullptr) t.viewmodel->punch();
        if (t.body_view != nullptr) t.body_view->punch();
        if (t.drops != nullptr) {
            spawn_drop(*t.drops, drop.block_id, drop.count, *t.camera);
        }
    }
}

} // namespace detail
} // namespace vk1
