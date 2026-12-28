// The item in hand's press, split from `vk_edit.cpp` at the line cap. See `vk_edit_internal.hpp`.
//
// The kinds are `data/items.json`'s own (`core/item_registry.hpp`): `pour` and `fill` write a
// block or empty a source, `swap` is a rod's cast, the two eggs ask for an entity, and `wand` is
// its own tool over the paste plan (`src/client/makers/vk_block_tools.cpp`). The kinds that
// are not world edits report through `EditInput` instead of writing blocks.

#include "src/client/player/vk_edit_internal.hpp"

#include "core/item_use.hpp"
#include "core/mob_loop.hpp"
#include "core/mining_progress.hpp"
#include "src/client/base/vk_actions.hpp"
#include "src/client/makers/vk_block_tools.hpp"
#include "src/client/mobs/vk_dummy.hpp"
#include "src/client/mobs/vk_mobs.hpp"
// The egg's feet are the body's own when a body drives the run, so the player's definition is
// needed here and not only in the file that declares the pointer.
#include "src/client/player/vk_player.hpp"
#include "world/block_editor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

// Where an egg's body goes: two blocks in front of the feet the player stands on, or -- for a
// run with no body, and for a press with nothing under the crosshair -- on the ground under the
// point the ray would reach. A body whose feet are the aimed cell's floor stands on a real
// surface; anything else would be a figure floating over the terrain it was placed against.
void egg_feet(const AimResult& aim, const Camera& camera, const PlayerBody* body,
              farlands::Vec3& out) {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    const double flat = std::hypot(static_cast<double>(forward[0]),
                                   static_cast<double>(forward[2]));
    const double ahead_x = flat > 1.0e-4 ? forward[0] / flat : 0.0;
    const double ahead_z = flat > 1.0e-4 ? forward[2] / flat : -1.0;
    if (body != nullptr && body->spawned()) {
        const farlands::Vec3 feet = body->position();
        out = farlands::Vec3{static_cast<float>(feet.x + ahead_x * 2.0),
                             feet.y,
                             static_cast<float>(feet.z + ahead_z * 2.0)};
        return;
    }
    if (aim.hit) {
        // The cell the ray would have placed a block into: its floor is the surface under the
        // crosshair, and its centre is the cell's own middle.
        out = farlands::Vec3{aim.place_position.x + 0.5f, aim.place_position.y,
                             aim.place_position.z + 0.5f};
        return;
    }
    // No body and nothing aimed: under the eye's floor. The standing eye sits 1.62 blocks above
    // the feet (`PlayerSim::get_camera_position`), and this is the only place the number is
    // needed: with a body, its feet are the answer and this is never used.
    constexpr float kEyeAboveFeet = 1.62f;
    out = farlands::Vec3{static_cast<float>(camera.x + ahead_x * 2.0),
                         camera.y - kEyeAboveFeet,
                         static_cast<float>(camera.z + ahead_z * 2.0)};
}

void use_press(VoxelEngine::BlockEditor& editor, const AimResult& aim, const Camera& camera,
               const PlayerBody* body, int held_block, const VoxelEngine::ItemUseAction* use,
               EditInput& state, MobSim* mobs, VoxelEngine::Inventory& inventory) {
    if (use != nullptr && use->is_wand()) {
        // A right click anchors the ghost on the cell a block would be placed in, and a second one
        // moves it there: both answers are the one `wand_ghost::anchor` call. A
        // press with nothing under the crosshair has no cell to stand a ghost on.
        if (!aim.hit) {
            std::printf("[v1] wand: no cell under the crosshair to anchor on\n");
        } else {
            std::string error;
            const bool anchored = wand_tool().anchor(
                editor, static_cast<int32_t>(std::floor(aim.place_position.x)),
                static_cast<int32_t>(std::floor(aim.place_position.y)),
                static_cast<int32_t>(std::floor(aim.place_position.z)), &error);
            if (anchored) {
                std::printf("[v1] wand: ghost anchored, %d cells\n", wand_tool().cells());
            } else {
                std::printf("[v1] wand: no ghost: %s\n", error.c_str());
            }
        }
        std::fflush(stdout);
        return;
    }
    // A held item with a `use` action acts on the press; a held block is placed as before.
    if (use != nullptr && use->has_use()) {
        if (VoxelEngine::use_places_block(*use)) {
            const VoxelEngine::BlockID pour = VoxelEngine::use_block(*use);
            const EditOutcome outcome = place_block(editor, aim, static_cast<int>(pour), body,
                                                    farlands::Vec3{camera.x, camera.y, camera.z});
            print_edit("used (pour)", aim, outcome);
            state.placed = outcome.ok;
        } else if (use->is_fill()) {
            const FillOutcome fill = fill_bucket(editor, aim, inventory);
            if (fill.ok) {
                state.filled = true;
                state.filled_item = fill.item;
                state.filled_item_id = fill.item_id;
                // A fill counts as a placement: the same weaker place stroke.
                state.placed = true;
                std::printf("[v1] used (fill): emptied %s at %d,%d,%d -> %s\n",
                            fill.liquid_name, fill.x, fill.y, fill.z, fill.item);
            } else {
                std::printf("[v1] use: fill needs a liquid source under the crosshair\n");
            }
            std::fflush(stdout);
        } else if (use->is_swap()) {
            // A rod and its thrown form are two items, so a cast swaps what is held.
            // The frame loop already has the one write
            // that changes the selected slot -- a bucket's fill names the item that goes into
            // it -- so the cast borrows it instead of a second slot path being learned.
            state.filled = true;
            state.filled_item = use->item_name;
            state.swapped = true;
            std::printf("[v1] used (swap): %s\n", use->item_name.c_str());
            std::fflush(stdout);
        } else if (use->is_dummy()) {
            // The dummy egg puts the frozen body down in front of the player: the egg is the
            // placement, and a second one replaces the first.
            farlands::Vec3 feet{};
            egg_feet(aim, camera, body, feet);
            // Facing back at whoever placed it, so the figure reads as a body and not as a box:
            // the model's front is its local -Z, and this turn points that at the eye.
            const float facing = static_cast<float>(
                std::atan2(static_cast<double>(feet.x) - camera.x,
                           static_cast<double>(feet.z) - camera.z));
            const float where[3] = {feet.x, feet.y, feet.z};
            if (!dummy_spawn(where, facing)) {
                std::printf("[v1] use (dummy egg): the dummy could not be placed there\n");
            }
            // A spawn counts as a placement, so the arm takes the weaker place stroke.
            state.placed = true;
            std::fflush(stdout);
        } else if (use->is_goblin_egg()) {
            // The goblin egg is answered by the same runner the run's own bodies come from:
            // `MobSim::spawn_at` builds one from `data/mobs.json` and the model the rest of the
            // frame already drives.
            farlands::Vec3 feet{};
            egg_feet(aim, camera, body, feet);
            if (mobs == nullptr) {
                std::printf("[v1] use (goblin egg): this run has no mobs to spawn into\n");
            } else if (mobs->spawn_at("goblin", feet)) {
                std::printf("[v1] use (goblin egg): goblin at %.2f,%.2f,%.2f\n",
                            static_cast<double>(feet.x), static_cast<double>(feet.y),
                            static_cast<double>(feet.z));
            } else {
                std::printf("[v1] use (goblin egg): the mob table has no goblin to place\n");
            }
            // Same as the dummy egg: a spawn takes the place stroke.
            state.placed = true;
            std::fflush(stdout);
        } else {
            std::printf("[v1] use: %s is not ported to V1\n", VoxelEngine::use_description(*use));
            std::fflush(stdout);
        }
        return;
    }
    // A block naming a toggle partner swaps the aimed cell for it on right-click.
    // This runs only on the plain-placement path -- a held item with a `use`
    // action above keeps its own answer. No shipped block names one today: the
    // campfire's lit state moved to its cook sim (`core/campfire.hpp`), which
    // writes the swap itself.
    if (aim.hit) {
        const VoxelEngine::BlockType& aimed =
            VoxelEngine::BlockRegistry::get_instance().get_block(
                static_cast<VoxelEngine::BlockID>(aim.block_id));
        if (aimed.toggle_with != 0) {
            const int32_t tx = static_cast<int32_t>(aim.position.x);
            const int32_t ty = static_cast<int32_t>(aim.position.y);
            const int32_t tz = static_cast<int32_t>(aim.position.z);
            editor.place_block(tx, ty, tz, aimed.toggle_with, true);
            EditOutcome outcome;
            outcome.ok = true;
            outcome.before = aim.block_id;
            outcome.after = static_cast<int>(aimed.toggle_with);
            outcome.written = outcome.after;
            print_edit("placed", aim, outcome);
            state.placed = true;
            return;
        }
    }
    const EditOutcome outcome = place_block(editor, aim, held_block, body,
                                            farlands::Vec3{camera.x, camera.y, camera.z},
                                            &inventory);
    print_edit("placed", aim, outcome);
    state.placed = outcome.ok;
}

void dummy_break_press(const ActionMap& actions, const Camera& camera, int held_block,
                       float delta, EditInput& state, const float eye[3], const float look[3],
                       double reach) {
    (void)camera;
    // No crack and no target: the mining progress belongs to a block, and this press is not on
    // one. The block behind the dummy is untouched until the dummy is gone.
    VoxelEngine::mining_reset(state.mining);
    state.has_target = false;
    state.printed_stage = -1;
    // The punch lands on the PRESS, so the first blow lands with the click and the interval is
    // only the cadence of the button while it is held.
    if (actions.pressed(Action::kMouseLeft)) {
        dummy_swing(eye, look, reach, VoxelEngine::mob_loop::player_swing_damage(held_block));
        state.punch_cooldown = VoxelEngine::mob_loop::kPunchInterval;
        ++state.swings;
    }
    state.punch_cooldown = std::max(0.0f, state.punch_cooldown - delta);
    if (state.punch_cooldown <= 0.0f) {
        dummy_swing(eye, look, reach, VoxelEngine::mob_loop::player_swing_damage(held_block));
        state.punch_cooldown = VoxelEngine::mob_loop::kPunchInterval;
        ++state.swings;
    }
}

void update_item_draw(const ActionMap& actions, int held_block, float delta, EditInput& state) {
    const VoxelEngine::ItemSheet* held_sheet =
        VoxelEngine::ItemRegistry::get_instance().get_item_sheet(
            static_cast<VoxelEngine::BlockID>(held_block));
    const bool drawable =
        held_sheet != nullptr && held_sheet->columns * held_sheet->rows > 1;
    constexpr float kItemDrawSeconds = 1.0f;
    if (drawable && actions.down(Action::kMouseRight)) {
        state.item_draw = std::min(1.0f, state.item_draw + delta / kItemDrawSeconds);
    } else {
        state.item_draw = std::max(0.0f, state.item_draw - delta / kItemDrawSeconds);
    }
}

void use_wand_place(VoxelEngine::BlockEditor& editor) {
    // The wand's left click confirms the ghost; it does not swing. The ghost is what gets
    // written, which is `wand_ghost::answer_for`'s answer for a left click with one.
    std::string error;
    const bool placed = wand_tool().place(editor, &error);
    std::printf("[v1] wand: %s%s%s\n", placed ? "placed the ghost" : "no write",
                error.empty() ? "" : ": ", error.c_str());
    std::fflush(stdout);
    // No `state.placed`: the wand's answer is its own, not a placement, so the
    // confirm writes blocks with no arm stroke.
}

} // namespace detail
} // namespace vk1
