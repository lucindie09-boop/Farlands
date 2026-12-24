#ifndef FARLANDS_CORE_ITEM_USE_HPP
#define FARLANDS_CORE_ITEM_USE_HPP

// The engine-free rule for `data/items.json`'s optional `use` object: what a held
// item's right click does, as plain values.
//
// The registry already resolves the action (its `block` and `item` names are turned
// into ids at load time). This file is the one place that decides which kinds a
// renderer can carry out and what a kind is called in a run's own line, so the
// windowed renderer and the Godot adapter cannot drift on the answer.
//
// `use_is_supported` answers for a WRITE into the world, so only `pour` is true: that is
// the one kind whose whole effect is `BlockEditor::place_block`.
//
// V1's edit path acts on more than that rule names (`src/client/player/vk_edit_use.cpp`): `fill`
// empties a source through `core/bucket_fill.hpp`, a `swap` (a rod and its thrown form)
// puts the partner item in the held slot, and `wand` is its own tool over the paste plan
// (`src/client/makers/vk_block_tools.cpp`'s `WandTool`). The two eggs are refused: no call in
// `src/client` makes the body they ask for, so the press names the entity and the missing
// layer instead of writing the item into the world as a block.

#include "core/block_types.hpp"
#include "core/item_registry.hpp"

namespace VoxelEngine {

// True when the action writes a block into the world by itself.
[[nodiscard]] bool use_places_block(const ItemUseAction& action) noexcept;

// The block a right click writes, or AIR when the action writes none.
[[nodiscard]] BlockID use_block(const ItemUseAction& action) noexcept;

// The kind as written in items.json, or "none" for an item with no use entry.
[[nodiscard]] const char* use_description(const ItemUseAction& action) noexcept;

// True for the kinds this renderer can act on: `pour` only.
[[nodiscard]] bool use_is_supported(const ItemUseAction& action) noexcept;

} // namespace VoxelEngine

#endif // FARLANDS_CORE_ITEM_USE_HPP
