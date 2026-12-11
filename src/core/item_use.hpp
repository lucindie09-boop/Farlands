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
// V1 can carry out `pour` only: it writes a block into the cell the crosshair names,
// which is the editor's own placement path. `fill` needs the liquid lab's reader,
// `wand` needs the game's wand layer, and `dummy` / `goblin` need the entities
// themselves, so those are reported as unsupported rather than silently ignored.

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
