// The item in hand's press, split from `vk_edit.cpp` at the line cap. See `vk_edit_internal.hpp`.
//
// The kinds are `data/items.json`'s own (`core/item_registry.hpp`): `pour` and `fill` write a
// block or empty a source, `swap` is a rod's cast, the two eggs ask for an entity, and `wand` is
// its own tool over the paste plan (`tools/vk/vk_block_tools.cpp`). The game's half is
// `PlayerController::use_item` (`src/godot_bindings/player_controller_interact.cpp`), which
// raises a signal for the three that are not world edits.

#include "tools/vk/vk_edit_internal.hpp"

#include "core/item_use.hpp"
#include "tools/vk/vk_block_tools.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

void use_press(VoxelEngine::BlockEditor& editor, const AimResult& aim, const Camera& camera,
               const PlayerBody* body, int held_block, const VoxelEngine::ItemUseAction* use,
               EditInput& state) {
    if (use != nullptr && use->is_wand()) {
        // A right click anchors the ghost on the cell a block would be placed in, and a second one
        // moves it there: the game's two answers are one call (`wand_ghost::anchor_from_hit`). A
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
            const FillOutcome fill = fill_bucket(editor, aim);
            if (fill.ok) {
                state.filled = true;
                state.filled_item = fill.item;
                std::printf("[v1] used (fill): emptied %s at %d,%d,%d -> %s\n",
                            fill.liquid_name, fill.x, fill.y, fill.z, fill.item);
            } else {
                std::printf("[v1] use: fill needs a liquid source under the crosshair\n");
            }
            std::fflush(stdout);
        } else if (use->is_swap()) {
            // A rod and its thrown form are two items, so a cast swaps what is held
            // (`PlayerController::swap_held_item`). The frame loop already has the one write
            // that changes the selected slot -- a bucket's fill names the item that goes into
            // it -- so the cast borrows it instead of a second slot path being learned.
            state.filled = true;
            state.filled_item = use->item_name;
            std::printf("[v1] used (swap): %s\n", use->item_name.c_str());
            std::fflush(stdout);
        } else if (use->is_dummy() || use->is_goblin_egg()) {
            // The game raises a signal and the tool that owns the entity makes it. V1's mobs
            // come from the run's own spawn ring (`vk_mob_spawn.hpp`) and no call makes one
            // on demand, so the egg has nothing to press: it names the body it wants and the
            // layer that is missing, rather than writing an item into the world as a block.
            std::printf("[v1] use (%s): the egg needs an entity spawn, which V1 has no call "
                        "for yet\n",
                        VoxelEngine::use_description(*use));
            std::fflush(stdout);
        } else {
            std::printf("[v1] use: %s is not ported to V1\n", VoxelEngine::use_description(*use));
            std::fflush(stdout);
        }
        return;
    }
    const EditOutcome outcome = place_block(editor, aim, held_block, body,
                                            farlands::Vec3{camera.x, camera.y, camera.z});
    print_edit("placed", aim, outcome);
    state.placed = outcome.ok;
}

void use_wand_place(VoxelEngine::BlockEditor& editor, EditInput& state) {
    // The wand's left click confirms the ghost; it does not swing. The ghost is what gets
    // written, which is `wand_ghost::answer_for`'s own answer for a left click with one.
    std::string error;
    const bool placed = wand_tool().place(editor, &error);
    std::printf("[v1] wand: %s%s%s\n", placed ? "placed the ghost" : "no write",
                error.empty() ? "" : ": ", error.c_str());
    std::fflush(stdout);
    state.placed = placed;
}

} // namespace detail
} // namespace vk1
