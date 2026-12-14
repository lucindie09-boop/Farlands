#ifndef FARLANDS_VK_EDIT_INTERNAL_HPP
#define FARLANDS_VK_EDIT_INTERNAL_HPP

// What `vk_edit.cpp` and `vk_edit_use.cpp` share: what a press does with the item in hand.
//
// Split along one responsibility, at the line cap. `vk_edit.cpp` decides the ray, the mining and
// the frame's two buttons; `vk_edit_use.cpp` is the item's own press -- the wand's anchor, a
// bucket's pour and fill, a rod's swap, the two eggs, and a block placed as before. Neither
// decides anything the other does, so the split changes no rule, only where it is written.

#include "core/item_registry.hpp"
#include "tools/vk/vk_edit.hpp"

namespace vk1 {
namespace detail {

// One right press, with the item in hand's `use` already resolved (`use` is null for an item
// with none, and for a block). Writes through the editor's own path, or says why it wrote
// nothing, and sets the state flag the frame loop reads.
void use_press(VoxelEngine::BlockEditor& editor, const AimResult& aim, const Camera& camera,
               const PlayerBody* body, int held_block, const VoxelEngine::ItemUseAction* use,
               EditInput& state);

// A wand's left click: the ghost the tool drew is written, and the frame's `placed` says whether
// the world changed.
void use_wand_place(VoxelEngine::BlockEditor& editor, EditInput& state);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_EDIT_INTERNAL_HPP
