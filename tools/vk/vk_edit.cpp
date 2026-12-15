// Aiming and editing, on top of the game's own selection ray and write path.
//
// See vk_edit.hpp for the rule this follows. The short version: this file supplies a
// ray and a "is the player in the way" test, and nothing else.

#include "tools/vk/vk_edit.hpp"

#include "core/bucket_fill.hpp"

#include "core/mob_loop.hpp"
#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_audio.hpp"

#include "core/block_types.hpp"
#include "core/inventory.hpp"
#include "core/item_pose_table.hpp"
#include "core/item_registry.hpp"
#include "core/item_use.hpp"
#include "core/mining.hpp"
#include "core/mining_progress.hpp"
#include "tools/vk/vk_actions.hpp"
#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_dummy.hpp"
#include "tools/vk/vk_edit_internal.hpp"
#include "engine/player_controller.hpp"
#include "tools/vk/vk_player.hpp"
#include "world/block_editor.hpp"
#include "world/block_placement.hpp"

#include "tools/vk/vk_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// The game's own placement rule, from `player_controller_place.cpp`: a cell that holds
// the player's body is the one write a placement refuses. It is the box test rather than
// a floor() comparison of the cell, because the body stands half a block off the grid.
[[nodiscard]] bool cell_hits_body(const PlayerBody* body, int32_t bx, int32_t by, int32_t bz) {
    if (body == nullptr || !body->spawned()) {
        return false;
    }
    const farlands::Vec3 feet = body->position();
    const farlands::Vec3 size = VoxelEngine::PlayerSim::STANDING_SIZE;
    const float min_x = static_cast<float>(bx);
    const float min_y = static_cast<float>(by);
    const float min_z = static_cast<float>(bz);
    const bool apart = min_x + 1.0f <= feet.x || min_x >= feet.x + size.x ||
                       min_y + 1.0f <= feet.y || min_y >= feet.y + size.y ||
                       min_z + 1.0f <= feet.z || min_z >= feet.z + size.z;
    return !apart;
}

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
    // the eye-origin rule the game's targeting keeps, without a second copy of it.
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

EditOutcome break_block(VoxelEngine::BlockEditor& editor, const AimResult& aim, int32_t held,
                        VoxelEngine::Inventory& inventory) {
    EditOutcome outcome;
    if (!aim.hit) {
        return outcome;
    }
    const int32_t x = static_cast<int32_t>(aim.position.x);
    const int32_t y = static_cast<int32_t>(aim.position.y);
    const int32_t z = static_cast<int32_t>(aim.position.z);
    outcome.before = editor.query_block(x, y, z);
    if (outcome.before == VoxelEngine::BlockIDs::AIR) {
        return outcome;
    }
    // The game's drop rule, and its room check: the thing the gate asks about is exactly the
    // thing the break hands over (`player_controller_mine.cpp`'s own note).
    const VoxelEngine::BlockDrop drop = VoxelEngine::resolve_block_drop(
        static_cast<VoxelEngine::BlockID>(outcome.before),
        static_cast<VoxelEngine::BlockID>(held));
    if (!inventory.can_add_block(drop.id, drop.count)) {
        std::printf("[v1] collect: pack full, %d x%d would not fit, block %d left whole\n",
                    static_cast<int>(drop.id), drop.count, outcome.before);
        std::fflush(stdout);
        return outcome;
    }
    editor.place_block(x, y, z, VoxelEngine::BlockIDs::AIR);
    outcome.after = editor.query_block(x, y, z);
    outcome.ok = outcome.before != outcome.after;
    if (outcome.ok) {
        inventory.add_block(drop.id, drop.count);
        std::printf("[v1] collect: %d x%d into the pack\n", static_cast<int>(drop.id), drop.count);
        std::fflush(stdout);
    }
    return outcome;
}

EditOutcome place_block(VoxelEngine::BlockEditor& editor, const AimResult& aim, int block,
                        const PlayerBody* body, const farlands::Vec3& player_pos) {
    EditOutcome outcome;
    if (!aim.hit || block <= 0) {
        return outcome;
    }
    // The game's own decision, not a second copy: the slab merge (which may move the write onto
    // the half it joins), the stair's rotation and the wall's thickening run on plain values.
    VoxelEngine::placement::Aim placement;
    placement.cell[0] = static_cast<int32_t>(aim.place_position.x);
    placement.cell[1] = static_cast<int32_t>(aim.place_position.y);
    placement.cell[2] = static_cast<int32_t>(aim.place_position.z);
    placement.hit_cell[0] = static_cast<int32_t>(aim.position.x);
    placement.hit_cell[1] = static_cast<int32_t>(aim.position.y);
    placement.hit_cell[2] = static_cast<int32_t>(aim.position.z);
    placement.hit_normal = aim.hit_normal;
    placement.hit_point = aim.hit_point;
    placement.target_block = editor.query_block(placement.cell[0], placement.cell[1],
                                                placement.cell[2]);
    placement.hit_block = aim.block_id;
    const VoxelEngine::placement::Result decision = VoxelEngine::placement::resolve(
        VoxelEngine::BlockRegistry::get_instance(), block, placement, player_pos);
    if (decision.block == 0) {
        // An occupied cell a merge does not change: the game refuses it rather than overwriting.
        return outcome;
    }
    const int32_t x = decision.cell[0];
    const int32_t y = decision.cell[1];
    const int32_t z = decision.cell[2];
    if (cell_hits_body(body, x, y, z)) {
        return outcome;
    }
    outcome.before = editor.query_block(x, y, z);
    editor.place_block(x, y, z, static_cast<VoxelEngine::BlockID>(decision.block));
    outcome.after = editor.query_block(x, y, z);
    outcome.ok = outcome.before != outcome.after;
    outcome.written = decision.block;
    outcome.merged = decision.merged;
    return outcome;
}

void print_edit(const char* what, const AimResult& aim, const EditOutcome& outcome) {
    if (!aim.hit) {
        std::printf("[v1] edit: %s aimed at nothing within %.1f blocks\n", what, kReach);
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] edit: %s at %.0f,%.0f,%.0f (place %.0f,%.0f,%.0f, block %d), "
                "%s, block %d -> %d, wrote %d%s\n",
                what, static_cast<double>(aim.position.x), static_cast<double>(aim.position.y),
                static_cast<double>(aim.position.z),
                static_cast<double>(aim.place_position.x),
                static_cast<double>(aim.place_position.y),
                static_cast<double>(aim.place_position.z), aim.block_id,
                outcome.ok ? "changed" : "refused", outcome.before, outcome.after,
                outcome.written, outcome.merged ? " (merge)" : "");
    // A block going in or out makes its sound from the cell it changed, not from the ears: the
    // listener is the camera, so the same edit across a valley is quieter and one behind the
    // player comes from behind. Played here because this is where an edit reports that it really
    // changed a cell.
    if (outcome.ok) {
        audio().play_at(std::strcmp(what, "placed") == 0 ? farlands::core::sound::Event::Place
                                                          : farlands::core::sound::Event::Break,
                         aim.place_position);
    }
    std::fflush(stdout);
}

AimResult edit_frame(const ActionMap& actions, VoxelEngine::BlockEditor& editor,
                     VoxelEngine::Inventory& inventory, const Camera& camera, int held_block,
                     const PlayerBody* body, bool demo, double now, EditInput& state, Mobs* mobs) {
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
                      Mobs* mobs) {
    state.placed = false;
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
                                                   farlands::Vec3{camera.x, camera.y, camera.z});
            print_edit("placed", aim, outcome);
            state.placed = outcome.ok;
        }
        return;
    }
    // Holding the left button mines; a right press places, on its edge. A held button is
    // one break at the end of it, not one per frame.
    const bool break_down = actions.down(Action::kMouseLeft);
    const bool place_pressed = actions.pressed(Action::kMouseRight);
    // The held item's own use, read once for both buttons: a wand's two clicks are its anchor and
    // its confirm rather than a placement and a swing, and the eggs and the rod are not placements
    // at all. One read, so the two buttons cannot disagree about what is in hand.
    const VoxelEngine::ItemUseAction* use =
        VoxelEngine::ItemRegistry::get_instance().get_item_use(
            static_cast<VoxelEngine::BlockID>(held_block));
    const bool wand_in_hand = use != nullptr && use->is_wand();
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

    const AimResult aim = aim_at_blocks(editor, camera, kReach);
    const int32_t bx = static_cast<int32_t>(aim.position.x);
    const int32_t by = static_cast<int32_t>(aim.position.y);
    const int32_t bz = static_cast<int32_t>(aim.position.z);
    const bool same_target = aim.hit && state.has_target && bx == state.target_x &&
                             by == state.target_y && bz == state.target_z;
    // A body in front of the crosshair is what the left button hits: the mob is asked first, at
    // the punch's reach, and the block behind it is left whole. The swing's number is the held
    // item's own, the same rule the game's damage chain uses.
    const bool on_mob = mobs != nullptr && mobs->aimed(camera, VoxelEngine::mob_loop::kPunchReach);
    // The dummy is the second thing a swing can land on, after the body that moves: a goblin
    // that walks in front of a dummy is what the player is aiming at, and the dummy is a body
    // somebody put down and left there.
    float eye_point[3] = {camera.x, camera.y, camera.z};
    float look[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, look);
    const bool on_dummy = !on_mob && dummy_aimed(eye_point, look, kReach);
    state.on_dummy = on_dummy;
    if (break_down && wand_in_hand) {
        // A wand's left click confirms the ghost; it does not swing (`use_wand_place`).
        if (actions.pressed(Action::kMouseLeft)) {
            use_wand_place(editor, state);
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
        // The game's cadence, not one swing a frame: the press arms the clock (the game's input
        // path does the same) and a blow lands when it runs out, so a held button swings every
        // kPunchInterval. Looking away clears the clock, so the next body starts a fresh one.
        if (actions.pressed(Action::kMouseLeft) && state.punch_cooldown <= 0.0f) {
            state.punch_cooldown = VoxelEngine::mob_loop::kPunchInterval;
        }
        state.punch_cooldown = std::max(0.0f, state.punch_cooldown - delta);
        if (state.punch_cooldown <= 0.0f) {
            mobs->player_swing(camera, VoxelEngine::mob_loop::kPunchReach,
                               VoxelEngine::mob_loop::player_swing_damage(held_block));
            state.punch_cooldown = VoxelEngine::mob_loop::kPunchInterval;
            ++state.swings;
        }
    } else if (break_down && on_dummy) {
        // A dummy takes the swing the way a body does, on the same cadence and with the held
        // item's own number (`vk_edit_use.cpp`), and the block behind it keeps its faces.
        dummy_break_press(actions, camera, held_block, delta, state, eye_point, look);
    } else if (break_down && aim.hit) {
        state.punch_cooldown = 0.0f;
        if (!same_target) {
            // A new block: the crack starts over, which is the game's own rule.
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
        // The room gate, as the game has it: the crack cannot finish while the pack has no space
        // for the drop, so a full pack leaves the block whole rather than eating it.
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
    } else if (place_pressed) {
        // The item in hand's own press: a wand anchors its ghost, a bucket pours or fills, a rod
        // swaps, an egg makes the body it names, and a block is placed. One subject, in
        // `vk_edit_use.cpp`, because the dispatch and the frame's buttons are two.
        use_press(editor, aim, camera, body, held_block, use, state, mobs);
    }
}

void run_mine_demo(const char* block_name, const char* tool_name, int32_t ticks) {
    // The game's own tables, read the way the frame loop reads them: the block file through
    // `vk_blocks.cpp`, the items through the registry. A name that does not resolve is a
    // typo, and saying which one is the whole point of a demo nobody can click.
    detail::load_block_table();
    std::ifstream items_file("data/items.json", std::ios::binary);
    std::ostringstream items_text;
    items_text << items_file.rdbuf();
    std::string items_error;
    if (!items_file || !VoxelEngine::ItemRegistry::get_instance().load_from_json(items_text.str(),
                                                                                &items_error)) {
        std::printf("[v1] mine-demo: items.json not read (%s), so every tool is bare-hand "
                    "speed\n",
                    items_error.c_str());
    }
    VoxelEngine::BlockRegistry& blocks = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockID block = blocks.get_block_id_by_name(block_name);
    if (block == VoxelEngine::BlockIDs::AIR) {
        std::printf("[v1] mine-demo: no block named '%s' in data/block_definitions.json\n",
                    block_name);
        std::fflush(stdout);
        return;
    }
    VoxelEngine::BlockID held = VoxelEngine::BlockIDs::AIR;
    const VoxelEngine::ItemToolStats* tool = nullptr;
    if (tool_name != nullptr && tool_name[0] != '\0') {
        held = VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(tool_name);
        tool = held != VoxelEngine::BlockIDs::AIR
                   ? VoxelEngine::ItemRegistry::get_instance().get_item_tool(held)
                   : nullptr;
        if (tool == nullptr || !tool->is_tool()) {
            std::printf("[v1] mine-demo: '%s' is not a tool in data/items.json, holding nothing\n",
                        tool_name);
            tool = nullptr;
            held = VoxelEngine::BlockIDs::AIR;
        }
    }
    const VoxelEngine::BlockType& type = blocks.get_block(block);
    const float speed = VoxelEngine::mining_speed_multiplier(block, held);
    const std::string tool_class = tool != nullptr ? tool->tool_class : std::string("hand");
    std::printf("[v1] mine-demo: %s (hardness %.2f, tool %s, speed %.2f), %d ticks at 60 Hz\n",
                block_name, static_cast<double>(type.hardness), tool_class.c_str(),
                static_cast<double>(speed), ticks);
    if (!(type.hardness > 0.0f)) {
        std::printf("[v1] mine-demo: %s is unbreakable, nothing happens\n", block_name);
        std::fflush(stdout);
        return;
    }
    VoxelEngine::MiningState mining;
    bool broke = false;
    int32_t tick = 0;
    for (; tick < ticks; ++tick) {
        const VoxelEngine::MiningStep step =
            VoxelEngine::mine_tick(mining, 1.0f / 60.0f, type.hardness, speed, true, true);
        std::printf("[v1] mine-demo: tick %d stage %d/%d progress %.3f\n", tick + 1,
                    step.stage + 1, VoxelEngine::kBreakStages,
                    static_cast<double>(mining.progress));
        if (step.broke) {
            broke = true;
            ++tick;
            break;
        }
    }
    const VoxelEngine::BlockDrop drop = VoxelEngine::resolve_block_drop(block, held);
    std::printf("[v1] mine-demo: %s after %d ticks (%.3f s), expected %.3f s; drop %d x%d\n",
                broke ? "BROKE" : "held", tick, static_cast<double>(tick) / 60.0,
                static_cast<double>(VoxelEngine::break_seconds(type.hardness, speed)),
                static_cast<int>(drop.id), drop.count);
    std::fflush(stdout);
}

void run_kit_demo(const char* item_name) {
    detail::load_block_table();
    VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    std::ifstream items_file("data/items.json", std::ios::binary);
    std::ostringstream items_text;
    items_text << items_file.rdbuf();
    std::string items_error;
    if (!items_file || !items.load_from_json(items_text.str(), &items_error)) {
        std::printf("[v1] kit: items.json not read (%s)\n", items_error.c_str());
        std::fflush(stdout);
        return;
    }
    VoxelEngine::ItemPoseTable poses;
    std::string pose_error;
    poses.load_from_json(items_text.str(), &pose_error);
    const VoxelEngine::BlockID id = items.get_item_id_by_name(item_name);
    if (id == VoxelEngine::BlockIDs::AIR) {
        std::printf("[v1] kit: no item named '%s' in data/items.json\n", item_name);
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] kit: %s id %d\n", item_name, static_cast<int>(id));
    const VoxelEngine::ItemUseAction* use = items.get_item_use(id);
    if (use != nullptr && use->has_use()) {
        std::printf("[v1] kit: use %s, %s\n", VoxelEngine::use_description(*use),
                    VoxelEngine::use_is_supported(*use) ? "carried out by V1"
                                                        : "not ported to V1");
        if (VoxelEngine::use_places_block(*use)) {
            const VoxelEngine::BlockType& placed = VoxelEngine::BlockRegistry::get_instance()
                                                       .get_block(VoxelEngine::use_block(*use));
            std::printf("[v1] kit: pours %s\n", placed.name != nullptr ? placed.name : "?");
        }
    } else {
        std::printf("[v1] kit: no use action\n");
    }
    const VoxelEngine::ItemToolStats* tool = items.get_item_tool(id);
    if (tool != nullptr && tool->is_tool()) {
        std::printf("[v1] kit: tool %s, tier %d, speed %.1f\n", tool->tool_class.c_str(),
                    tool->tier, static_cast<double>(tool->speed));
    } else {
        std::printf("[v1] kit: not a tool\n");
    }
    const char* pose = VoxelEngine::pose_name(poses.pose_for_id(id));
    std::printf("[v1] kit: pose %s\n", pose[0] != '\0' ? pose : "none");
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
