#ifndef FARLANDS_VK_EDIT_HPP
#define FARLANDS_VK_EDIT_HPP

// -----------------------------------------------------------------------------
// Aiming at a block and changing it, in V1.
//
// The rule is the game's, not this file's: the ray starts at the player's EYE
// (`PlayerController::get_aim_origin`) and goes along the LOOK direction
// (`get_aim_direction`), which V1's camera already is when the body drives it -- the
// body's eye is where the camera sits. The walk, the shape test for slabs and fences,
// the hit normal and the cell a block would be placed in all come from
// `VoxelEngine::BlockEditor::raycast_from_ray`, the same call the game's
// `ChunkManager::raycast_from_camera` makes; and the write goes through
// `BlockEditor::place_block`, so locking, light and the dirty chunk are that path's.
//
// What is here is only the two things the editor does not decide: which ray the input
// produces, and whether a placement would land inside the player.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/block_types.hpp"
#include "core/mining_progress.hpp"
#include "src/client/render/vk_scene.hpp"

#include <cstdint>
#include <string>

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {
class Window;
class ActionMap;
}

namespace VoxelEngine {
class BlockEditor;
class Inventory;
}

namespace vk1 {
namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


class PlayerBody;

// The selection ray's reach in blocks: the game's own 10.0, which every one of its interactions
// hard-codes (`raycast_from_camera(10.0)` in mining, placing, the bucket and the punch-versus-block
// check). Only the block outline defaults to 5.0, and that default is not the game's reach.
inline constexpr double kReach = 10.0;

// What the eye ray found, in world blocks. `place_position` is the cell a block would
// be placed in, which is the entry cell for a full cube and is computed per face for a
// shaped one.
struct AimResult {
    bool hit = false;
    farlands::Vec3 position{};        // the block that was hit
    farlands::Vec3 place_position{};  // the cell to place into
    int block_id = 0;
    farlands::Vec3 hit_normal{};
    farlands::Vec3 hit_point{};       // where on the face the ray landed
};

// The eye ray along the camera's own look direction. This is the one place V1 decides
// where a ray starts: the camera is the body's eye, so the two rules are one rule.
[[nodiscard]] AimResult aim_at_blocks(const VoxelEngine::BlockEditor& editor, const Camera& camera,
                                      double reach);

// Before and after, so the log line says what changed rather than that a call was made.
struct EditOutcome {
    bool ok = false;
    int before = 0;
    int after = 0;
    int written = 0;      // the id the placement rule resolved to
    bool merged = false;  // the rule completed a slab, a stair's family or a wall
};

// Break: the aimed block becomes air, through the game's write path. Kept for the script
// break below; a held left button goes through `mine_tick` instead.
//
// The game's whole break, not just the write: the block's own drop is resolved (`block_drop`,
// with a variant's collapse and the hammer's crush), the pack must have room for it
// (`can_add_block`, or the block stays whole), and then it goes into the pack. That is
// `PlayerController::break_block` (`player_controller_mine.cpp`). `held` is the tool in hand.
EditOutcome break_block(VoxelEngine::BlockEditor& editor, const AimResult& aim, int32_t held,
                        VoxelEngine::Inventory& inventory);

// Place: the held id (`block`, a block or an item) goes into the cell the ray would put it in.
// The held id is first turned into the block it places by `placement::offer_from_held`, which
// is the game's own step: a tool or a material refuses, and a torch becomes a torch block.
// Refused when that cell is inside the body, which is the game's one placement rule
// (`player_controller_place.cpp`, `cell_hits_player_body`).
// `player_pos` is the body's feet (the camera's position when no body drives the run): the
// stair rule reads the player's own quadrant, as the game's does.
// `inventory`, when given, is charged for what landed -- the item for a placed item, the block
// for a placed block -- so a placement can never duplicate the stack it writes.
EditOutcome place_block(VoxelEngine::BlockEditor& editor, const AimResult& aim, int block,
                        const PlayerBody* body, const farlands::Vec3& player_pos,
                        VoxelEngine::Inventory* inventory = nullptr);

// A bucket against a liquid source: the source empties and the bucket fills, in one
// write. The item's id is `data/items.json`'s (`water_bucket`, ...), resolved from the
// fluid's KIND before the cell is emptied -- the game's own order
// (`player_controller_place.cpp::fill_bucket_at_aim`): a source is a fluid state at
// depth 0 that is not falling, tried at the hit cell and then at the place cell; the
// item must exist and the pack must have room for it before anything is taken; and the
// swap itself is `apply_bucket_fill`, the game's held_count rule. `inventory` is read
// for the room check only -- the swap runs where the frame loop applies `filled`.
struct FillOutcome {
    bool ok = false;
    const char* item = nullptr;         // the filled bucket's item name
    int32_t item_id = 0;                // the same, as the registry's id
    const char* liquid_name = nullptr;  // the source's block name
    int32_t liquid_id = 0;
    int32_t x = 0, y = 0, z = 0;
};

[[nodiscard]] FillOutcome fill_bucket(VoxelEngine::BlockEditor& editor, const AimResult& aim,
                                      VoxelEngine::Inventory& inventory);

// The swap a fill makes (`fill_bucket_at_aim`'s tail): a stack of more than one gives one
// back and the filled bucket joins the pack through `add_block`; a single bucket IS the
// filled one, so its slot is rewritten.
void apply_bucket_fill(VoxelEngine::Inventory& inventory, VoxelEngine::BlockID filled);

// The state the frame loop owns between frames: the two buttons' edges, the clock the
// scripted edits run on, and the mining progress on the aimed block.
struct EditInput {
    bool break_down = false;
    bool place_down = false;
    double demo_start = -1.0;
    // The hold-to-break progress, from `core/mining_progress.hpp`: the same rule the game
    // mines with, so V1 breaks a block in the game's own time and shows the same stages.
    VoxelEngine::MiningState mining{};
    // G's edge, tracked beside the buttons': the goblin tool's spawn key is not an action
    // in the game either, so its state lives with the rest of this frame's edit input.
    bool goblin_key_down = false;
    // The block the progress belongs to. A different cell -- or no hit at all -- drops it.
    bool has_target = false;
    int32_t target_x = 0;
    int32_t target_y = 0;
    int32_t target_z = 0;
    // The stage last printed, so a headless run shows each stage once and not once a frame.
    int32_t printed_stage = -1;
    // The block a tick just broke, for the chips: set on the break, read and cleared by the
    // frame loop that draws them.
    bool broke = false;
    // Set when a right press really wrote a block: the game's `block_placed`, not the button.
    bool placed = false;
    // Set when the right press was a use of a crafting table: the frame loop opens the table's
    // screen, which is the game's `crafting_table_used` signal.
    bool table_used = false;
    // Set when a bucket filled: the frame loop puts the named item in the selected slot.
    // `filled_item_id` is the registry id a fill resolved (0 for a swap, whose partner is
    // only a name until the session looks it up).
    bool filled = false;
    // A screen owns the world's input this frame (`Hud::screen_open`): the game's
    // `_unhandled_input` returns before it reads the buttons, so no break, place, use or
    // punch runs while one is up. The caller sets it before `edit_frame`.
    bool ui_open = false;
    // The wand's `wand_menu` action pressed while the wand is in hand: the frame loop
    // toggles the build menu on it. While the menu itself is up the action is swallowed
    // with every other input, as the game's own gate does.
    bool wand_menu_toggle = false;
    // Whether the held item is the wand this frame, reported every frame so the frame loop
    // can close the menu and the ghost when the wand is put away (`wand.cpp::_process`).
    bool wand_held = false;
    std::string filled_item;
    int32_t filled_item_id = 0;
    // Set when the use was a swap (a rod's cast): the game's `item_swapped` signal, which the
    // viewmodel answers with a full punch where every other use answers `block_placed` with
    // the weaker place stroke.
    bool swapped = false;
    int32_t broke_id = 0;
    int32_t broke_x = 0;
    int32_t broke_y = 0;
    int32_t broke_z = 0;
    // The previous frame's time, for the delta the progress accumulates over.
    double last_now = -1.0;
    // The punch's clock while a body is under the crosshair: a press swings, and a held button
    // swings again every `mob_loop::kPunchInterval`. Cleared when no body is aimed.
    float punch_cooldown = 0.0f;
    // A dummy stood under the crosshair this frame: the block behind it is not aimed, not
    // mined, not outlined, and a placement against it is refused (`vk_dummy.hpp`).
    bool on_dummy = false;
    int32_t swings = 0;  // every swing this run made, for the log
    // A sheet item's draw progress, 0..1: while the right button is held on a multi-cell
    // sheet (the bow's four frames are its pull) it climbs at `kItemDrawSeconds` and it
    // sinks back when the button lifts. The viewmodel reads it as the frame index; the
    // edit path itself writes nothing for a draw.
    float item_draw = 0.0f;
};

// One frame of editing. Keyboard and mouse: a left press breaks, a right press places,
// each on the press edge, so a held button is one edit. The two buttons are the game's own
// actions (`mouse_click_left` / `mouse_click_right`), so a rebound button or another source
// edits the same way a mouse does. With `demo` set there is no input at all: at 6 s the script
// looks down until the ray finds ground and breaks it, and at 6.5 s it puts the block back. A
// run nobody drives cannot show an edit otherwise, and the numbers are the point.
void apply_edit_frame(const ActionMap& actions, VoxelEngine::BlockEditor& editor,
                      VoxelEngine::Inventory& inventory, const Camera& camera, int held_block,
                      const PlayerBody* body, bool demo, double now, EditInput& state,
                      MobSim* mobs = nullptr);

// `mobs`, when the run has any, is the interaction path's other half: a body in front of the
// crosshair inside the punch's own reach takes the left button's press and the block behind it
// is left alone. The swing's number is `core/mob_loop::player_swing_damage` on the held item.
// The frame's whole edit path: the buttons (or the script) and then the ray the outline
// draws, so the mark shown is the block the press would have changed.
[[nodiscard]] AimResult edit_frame(const ActionMap& actions, VoxelEngine::BlockEditor& editor,
                                   VoxelEngine::Inventory& inventory, const Camera& camera,
                                   int held_block, const PlayerBody* body, bool demo, double now,
                                   EditInput& state, MobSim* mobs = nullptr);

// The log line: the ray, then what the write did.
void print_edit(const char* what, const AimResult& aim, const EditOutcome& outcome);

// `--mine-demo block,tool[,ticks]`: hold the button on a named block with a named tool
// for N ticks at 60 Hz, printing the stage after each one and the drop at the end. The
// names are the game's (`stone`, `cactus_pickaxe`), through the same tables and the same
// rule the frame loop uses, so the numbers in the log are the numbers the rule gives. No
// window and no GPU, so a machine without either can still run it.
void run_mine_demo(const char* block_name, const char* tool_name, int32_t ticks);

// `data/items.json` through the game's registry, once. The frame loop's `use` path and
// the fill path need the item table; a run with no demo never loaded it before, so an
// item in hand could not act at all. False with the file's own error when it is missing.
bool ensure_item_table(std::string& error);

// `--kit-demo <item>`: one item as the registry resolves it -- its `use` action and whether
// V1 can carry it out, its `tool` stats, and the `pose` the file names. Headless: it loads the
// game's two tables and prints, so a machine with no window can check what an item is.
void run_kit_demo(const char* item_name);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_EDIT_HPP
