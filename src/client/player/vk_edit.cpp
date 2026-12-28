// Aiming and editing, on top of the shared selection ray and write path.
//
// See vk_edit.hpp for the rule this follows. The short version: this file supplies a
// ray and a "is the player in the way" test, and nothing else. `vk_edit_blocks.cpp`
// owns the break/place writes and their log line; `vk_edit_use.cpp` owns the held
// item's own press.

#include "src/client/player/vk_edit.hpp"

#include "core/mob_loop.hpp"
#include "src/client/mobs/vk_mobs.hpp"

#include "core/block_types.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"
#include "core/item_use.hpp"
#include "core/mining.hpp"
#include "core/mining_progress.hpp"
#include "src/client/base/vk_actions.hpp"
#include "src/client/mobs/vk_dummy.hpp"
#include "src/client/player/vk_edit_internal.hpp"
#include "src/client/player/vk_player.hpp"
#include "world/block_editor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {
namespace {

// The demo's ray: straight ahead first, then further down, until it finds ground. A
// scripted run cannot be aimed by hand, and a horizontal ray over a downhill slope hits
// nothing at all within reach.
[[nodiscard]] AimResult aim_down_until_hit(const VoxelEngine::BlockEditor& editor,
                                           const Camera& camera) {
    static const float kPitches[] = {-35.0f, -55.0f, -75.0f, -89.0f};
    for (const float degrees : kPitches) {
        Camera probe = camera;
        probe.pitch = degrees * kDegreesToRadians;
        const AimResult aim = aim_at_blocks(editor, probe, kReach);
        if (aim.hit) {
            return aim;
        }
    }
    return AimResult{};
}

} // namespace

AimResult aim_at_blocks(const VoxelEngine::BlockEditor& editor, const Camera& camera,
                        double reach) {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    // The origin is the camera's position, which is the eye: `PlayerBody` puts the camera
    // on `PlayerSim::get_camera_position`, and the free-fly camera is a camera. That is
    // the eye-origin rule, without a second copy of it.
    const farlands::Vec3 origin{camera.x, camera.y, camera.z};
    const farlands::Vec3 direction{forward[0], forward[1], forward[2]};
    const VoxelEngine::RaycastResult result = editor.raycast_from_ray(origin, direction, reach);
    AimResult aim;
    aim.hit = result.success;
    aim.position = result.position;
    aim.place_position = result.place_position;
    aim.block_id = result.block_id;
    aim.hit_normal = result.hit_normal;
    aim.hit_point = result.hit_point;
    return aim;
}

AimResult edit_frame(const ActionMap& actions, VoxelEngine::BlockEditor& editor,
                     VoxelEngine::Inventory& inventory, const Camera& camera, int held_block,
                     const PlayerBody* body, bool demo, double now, EditInput& state, MobSim* mobs) {
    apply_edit_frame(actions, editor, inventory, camera, held_block, body, demo, now, state, mobs);
    AimResult aim = aim_at_blocks(editor, camera, kReach);
    // A dummy in front of the crosshair is what the press would change, so the block behind it
    // is not outlined and does not carry a crack: the mark on the screen is the thing the
    // button acts on, which is the rule the outline exists for.
    if (state.on_dummy) {
        aim.hit = false;
    }
    return aim;
}

void apply_edit_frame(const ActionMap& actions, VoxelEngine::BlockEditor& editor,
                      VoxelEngine::Inventory& inventory, const Camera& camera, int held_block,
                      const PlayerBody* body, bool demo, double now, EditInput& state,
                      MobSim* mobs) {
    state.placed = false;
    state.table_used = false;
    state.campfire_used = false;
    state.wand_menu_toggle = false;
    if (demo) {
        // Two one-shot windows, half a second apart: wide enough for a frame to land in
        // them at 6 ms a frame, and late enough that the body has walked its script first.
        if (state.demo_start < 0.0) {
            state.demo_start = now;
        }
        const double elapsed = now - state.demo_start;
        if (!state.break_down && elapsed >= 5.5 && elapsed < 5.8) {
            state.break_down = true;
            const AimResult aim = aim_down_until_hit(editor, camera);
            // The chips and the break signal are the frame loop's: tell it what broke.
            const EditOutcome outcome = break_block(editor, aim, held_block, inventory);
            if (outcome.ok) {
                state.broke = true;
                state.broke_id = aim.block_id;
                state.broke_x = static_cast<int32_t>(aim.position.x);
                state.broke_y = static_cast<int32_t>(aim.position.y);
                state.broke_z = static_cast<int32_t>(aim.position.z);
            }
            print_edit("broke", aim, outcome);
        } else if (state.break_down && !state.place_down && elapsed >= 6.0 && elapsed < 6.3) {
            state.place_down = true;
            const AimResult aim = aim_down_until_hit(editor, camera);
            const EditOutcome outcome = place_block(editor, aim, held_block, body,
                                                   farlands::Vec3{camera.x, camera.y, camera.z},
                                                   &inventory);
            print_edit("placed", aim, outcome);
            state.placed = outcome.ok;
        }
        return;
    }
    // The held item's own use, read once for both buttons: a wand's two clicks are its anchor and
    // its confirm rather than a placement and a swing, and the eggs and the rod are not placements
    // at all. One read, so the two buttons cannot disagree about what is in hand. It is also the
    // frame loop's wand-held answer and the menu toggle's gate, so it is computed before the
    // screen gate below rather than after it.
    const VoxelEngine::ItemUseAction* use =
        VoxelEngine::ItemRegistry::get_instance().get_item_use(
            static_cast<VoxelEngine::BlockID>(held_block));
    const bool wand_in_hand = use != nullptr && use->is_wand();
    state.wand_held = wand_in_hand;
    if (state.ui_open) {
        // A screen owns the input: no break, place, use or punch runs while one is up -- and
        // the wand's own menu key is swallowed with them, which is why the toggle below cannot
        // close the menu it opened.
        state.break_down = false;
        state.place_down = false;
        state.on_dummy = false;
        state.item_draw = 0.0f;
        VoxelEngine::mining_reset(state.mining);
        state.has_target = false;
        state.printed_stage = -1;
        state.punch_cooldown = 0.0f;
        return;
    }
    // Holding the left button mines; a right press places, on its edge. A held button is
    // one break at the end of it, not one per frame.
    const bool break_down = actions.down(Action::kMouseLeft);
    const bool place_pressed = actions.pressed(Action::kMouseRight);
    if (wand_in_hand && actions.pressed(Action::kWandMenu)) {
        // The wand's menu key toggles the build menu while the wand is held; the frame loop
        // opens or closes it.
        state.wand_menu_toggle = true;
    }
    state.break_down = break_down;
    state.place_down = actions.down(Action::kMouseRight);

    // The frame's own delta, from the clock the caller already stamps everything with. A
    // first frame, a pinned clock or a hitch longer than a tenth of a second contributes
    // nothing rather than a jump.
    float delta = 0.0f;
    if (state.last_now >= 0.0 && now > state.last_now) {
        delta = static_cast<float>(std::min(now - state.last_now, 0.1));
    }
    state.last_now = now;

    update_item_draw(actions, held_block, delta, state);

    const AimResult aim = aim_at_blocks(editor, camera, kReach);
    const int32_t bx = static_cast<int32_t>(aim.position.x);
    const int32_t by = static_cast<int32_t>(aim.position.y);
    const int32_t bz = static_cast<int32_t>(aim.position.z);
    const bool same_target = aim.hit && state.has_target && bx == state.target_x &&
                             by == state.target_y && bz == state.target_z;
    // The block's own distance along the eye ray: what the body hit test compares a body's
    // hit distance against before it lets the body take the swing (`t <= block_dist`). Without
    // it a body behind a wall absorbed every click and the wall could not be mined.
    double block_at = 1.0e30;
    if (aim.hit) {
        const double dx = static_cast<double>(camera.x) - static_cast<double>(aim.hit_point.x);
        const double dy = static_cast<double>(camera.y) - static_cast<double>(aim.hit_point.y);
        const double dz = static_cast<double>(camera.z) - static_cast<double>(aim.hit_point.z);
        block_at = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    float eye_point[3] = {camera.x, camera.y, camera.z};
    float look[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, look);
    // A body in front of the crosshair is what the left button hits, at the punch's reach, and so
    // is a dummy; whichever of the two is NEAREST wins, and a body further away than the block it
    // stands in front of loses to that block. The swing's number is the held item's own, the same
    // rule the damage chain uses.
    const farlands::Vec3 aim_origin{camera.x, camera.y, camera.z};
    const farlands::Vec3 aim_look{look[0], look[1], look[2]};
    const float mob_at = mobs != nullptr
                             ? mobs->aimed_at(aim_origin, aim_look, VoxelEngine::mob_loop::kPunchReach)
                             : -1.0f;
    const float dummy_at =
        dummy_aimed_at(eye_point, look, VoxelEngine::mob_loop::kPunchReach);
    const bool on_mob =
        mob_at >= 0.0f && static_cast<double>(mob_at) <= block_at &&
        (dummy_at < 0.0f || mob_at < dummy_at);
    const bool on_dummy =
        !on_mob && dummy_at >= 0.0f && static_cast<double>(dummy_at) <= block_at;
    state.on_dummy = on_dummy;
    if (break_down && wand_in_hand) {
        // A wand's left click confirms the ghost; it does not swing.
        if (actions.pressed(Action::kMouseLeft)) {
            use_wand_place(editor);
        }
        // No mining and no punch while a wand is in hand: the tool owns the button.
        VoxelEngine::mining_reset(state.mining);
        state.has_target = false;
        state.printed_stage = -1;
        state.punch_cooldown = 0.0f;
    } else if (break_down && on_mob) {
        // No crack: the mining progress belongs to the block that is not being struck.
        VoxelEngine::mining_reset(state.mining);
        state.has_target = false;
        state.printed_stage = -1;
        // The swing lands on the PRESS, so the first blow lands with the click; the interval
        // is only the cadence of the button while it is held. Looking away clears the clock,
        // so the next body starts a fresh one.
        // The sprint bonus: a sprinting attacker adds its facing * 0.5 and 0.1 up, so the
        // victim inherits the attacker's momentum. The sim's own sprint state decides, not
        // the key: it needs the forward and the ground too.
        farlands::Vec3 extra{};
        if (body != nullptr && std::strcmp(body->state_name(), "sprinting") == 0) {
            const double flat = std::sqrt(static_cast<double>(look[0]) * look[0] +
                                          static_cast<double>(look[2]) * look[2]);
            if (flat > 0.001) {
                extra = farlands::Vec3{static_cast<float>(look[0] / flat * 0.5), 0.1f,
                                       static_cast<float>(look[2] / flat * 0.5)};
            }
        }
        if (actions.pressed(Action::kMouseLeft)) {
            mobs->player_swing(aim_origin, aim_look, VoxelEngine::mob_loop::kPunchReach,
                               VoxelEngine::mob_loop::player_swing_damage(held_block), extra);
            state.punch_cooldown = VoxelEngine::mob_loop::kPunchInterval;
            ++state.swings;
        }
        state.punch_cooldown = std::max(0.0f, state.punch_cooldown - delta);
        if (state.punch_cooldown <= 0.0f) {
            mobs->player_swing(aim_origin, aim_look, VoxelEngine::mob_loop::kPunchReach,
                               VoxelEngine::mob_loop::player_swing_damage(held_block), extra);
            state.punch_cooldown = VoxelEngine::mob_loop::kPunchInterval;
            ++state.swings;
        }
    } else if (break_down && on_dummy) {
        // A dummy takes the swing the way a body does, on the same cadence and with the held
        // item's own number, and the block behind it keeps its faces.
        dummy_break_press(actions, camera, held_block, delta, state, eye_point, look,
                          VoxelEngine::mob_loop::kPunchReach);
    } else if (break_down && aim.hit) {
        state.punch_cooldown = 0.0f;
        if (!same_target) {
            // A new block: the crack starts over.
            VoxelEngine::mining_reset(state.mining);
            state.has_target = true;
            state.target_x = bx;
            state.target_y = by;
            state.target_z = bz;
            state.printed_stage = -1;
        }
        const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
        const int block = editor.query_block(bx, by, bz);
        const VoxelEngine::BlockType& type = registry.get_block(static_cast<VoxelEngine::BlockID>(block));
        const float speed =
            VoxelEngine::mining_speed_multiplier(static_cast<VoxelEngine::BlockID>(block),
                                                 static_cast<VoxelEngine::BlockID>(held_block));
        // The room gate: the crack cannot finish while the pack has no space for the drop,
        // so a full pack leaves the block whole rather than eating it.
        const VoxelEngine::BlockDrop drop = VoxelEngine::resolve_block_drop(
            static_cast<VoxelEngine::BlockID>(block),
            static_cast<VoxelEngine::BlockID>(held_block));
        const bool room = inventory.can_add_block(drop.id, drop.count);
        const VoxelEngine::MiningStep step = VoxelEngine::mine_tick(
            state.mining, delta, type.hardness, speed, true, room);
        // Each stage once, so the log reads as progress rather than as a count of frames.
        if (step.stage != state.printed_stage) {
            std::printf("[v1] mine: stage %d/%d at %d,%d,%d (%.2f), block %d, speed %.2f\n",
                        step.stage + 1, VoxelEngine::kBreakStages, bx, by, bz,
                        static_cast<double>(state.mining.progress), block,
                        static_cast<double>(speed));
            std::fflush(stdout);
            state.printed_stage = step.stage;
        }
        if (step.broke) {
            state.has_target = false;
            state.printed_stage = -1;
            // The chips are the frame loop's: it draws them, so it is told what broke.
            state.broke = true;
            state.broke_id = block;
            state.broke_x = bx;
            state.broke_y = by;
            state.broke_z = bz;
            print_edit("broke", aim, break_block(editor, aim, held_block, inventory));
        }
    } else {
        // Released, or looking at nothing: the crack goes and the progress with it, and so does
        // the punch's clock.
        VoxelEngine::mining_reset(state.mining);
        state.has_target = false;
        state.printed_stage = -1;
        state.punch_cooldown = 0.0f;
    }
    if (place_pressed && on_dummy) {
        // A right press with the dummy under the crosshair writes nothing: the cell it would
        // land in holds a body, which is the same refusal a cell holding the player gets.
        std::printf("[v1] dummy: in the way, nothing placed\n");
        std::fflush(stdout);
    } else if (place_pressed && aim.hit &&
               aim.block_id == static_cast<int>(
                   VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(
                       "crafting_table"))) {
        // A crafting table under the crosshair is USED, not built against. It raises the
        // table-used flag, which opens the 3x3 screen; the frame loop reads the flag.
        state.table_used = true;
        std::printf("[v1] table: the press uses the table at %d,%d,%d\n",
                    static_cast<int>(aim.position.x), static_cast<int>(aim.position.y),
                    static_cast<int>(aim.position.z));
        std::fflush(stdout);
    } else if (place_pressed && aim.hit &&
               (aim.block_id == static_cast<int>(
                    VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(
                        "campfire")) ||
                aim.block_id == static_cast<int>(
                    VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(
                        "campfire_lit")))) {
        // A campfire under the crosshair is USED, not built against: the press opens its
        // cook screen, and the lit state belongs to its fuel and cook, not to a click.
        state.campfire_used = true;
        state.campfire_x = static_cast<int32_t>(aim.position.x);
        state.campfire_y = static_cast<int32_t>(aim.position.y);
        state.campfire_z = static_cast<int32_t>(aim.position.z);
        std::printf("[v1] campfire: the press opens the fire at %d,%d,%d\n",
                    static_cast<int>(aim.position.x), static_cast<int>(aim.position.y),
                    static_cast<int>(aim.position.z));
        std::fflush(stdout);
    } else if (place_pressed) {
        // The item in hand's own press: a wand anchors its ghost, a bucket pours or fills, a rod
        // swaps, an egg makes the body it names, and a block is placed. One subject, in
        // `vk_edit_use.cpp`, because the dispatch and the frame's buttons are two.
        use_press(editor, aim, camera, body, held_block, use, state, mobs, inventory);
    }
}

} // namespace detail
} // namespace vk1
