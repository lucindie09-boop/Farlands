#ifndef FARLANDS_VK_EDIT_INTERNAL_HPP
#define FARLANDS_VK_EDIT_INTERNAL_HPP

// What `vk_edit.cpp` and `vk_edit_use.cpp` share: what a press does with the item in hand.
//
// Split along one responsibility, at the line cap. `vk_edit.cpp` decides the ray, the mining and
// the frame's two buttons; `vk_edit_use.cpp` is the item's own press -- the wand's anchor, a
// bucket's pour and fill, a rod's swap, the two eggs, and a block placed as before. Neither
// decides anything the other does, so the split changes no rule, only where it is written.

#include "core/item_registry.hpp"
#include "src/client/player/vk_actions.hpp"
#include "src/client/player/vk_edit.hpp"

namespace VoxelEngine {
class Inventory;
}

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {
namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;



// One right press, with the item in hand's `use` already resolved (`use` is null for an item
// with none, and for a block). Writes through the editor's own path, or says why it wrote
// nothing, and sets the state flag the frame loop reads.
//
// `mobs` is the goblin egg's half: the egg asks the same runner the run's bodies come from for
// one more, so the body it makes is the mob the rest of the frame already drives. Null in a run
// with no mobs, which the egg reports. `inventory` is what a placement is charged against.
void use_press(VoxelEngine::BlockEditor& editor, const AimResult& aim, const Camera& camera,
               const PlayerBody* body, int held_block, const VoxelEngine::ItemUseAction* use,
               EditInput& state, MobSim* mobs, VoxelEngine::Inventory& inventory);

// A sheet item's draw clock (`EditInput::item_draw`): while the right button is held on a
// multi-cell sheet -- the bow's four frames are its pull -- the progress climbs at
// `kItemDrawSeconds` and sinks back when the button lifts. The viewmodel reads it as the
// frame index; the edit path itself writes nothing for a draw.
void update_item_draw(const ActionMap& actions, int held_block, float delta, EditInput& state);

// A wand's left click: the ghost the tool drew is written, and the frame's `placed` says whether
// the world changed.
void use_wand_place(VoxelEngine::BlockEditor& editor);

// The left button while a dummy stands under the crosshair (`vk_dummy.hpp`): the same swing
// cadence a body gets, the held item's own number, and no mining -- the block behind the dummy
// keeps its faces. `eye` and `look` are the frame's aim ray, already computed by the caller.
void dummy_break_press(const ActionMap& actions, const Camera& camera, int held_block,
                       float delta, EditInput& state, const float eye[3], const float look[3],
                       double reach);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_EDIT_INTERNAL_HPP
