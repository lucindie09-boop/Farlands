#ifndef FARLANDS_SAVE_NAMES_HPP
#define FARLANDS_SAVE_NAMES_HPP

// -----------------------------------------------------------------------------
// The name half of the save format's id dictionary.
//
// Save bodies keep compact numeric ids (the positional registry ids of the build
// that wrote them); a dictionary section maps each used id to the NAME the
// registry gave it. On load the name is resolved against THIS build's
// registries, so reordering block_definitions.json or items.json cannot move a
// saved block onto a different id -- the name is what survives, the number is
// only a key into the file's own table.
//
// Resolution order is block names and their "aliases", then item names and
// theirs. A name nothing resolves lands on the "missing_block" placeholder, the
// loud checker-textured block appended to block_definitions.json, so removed
// content shows up in the world instead of silently becoming something else.
// -----------------------------------------------------------------------------

#include "core/block_types.hpp"
#include "core/item_registry.hpp"

#include <cstdint>
#include <string>

namespace VoxelEngine {

// The registered name an id writes into a dictionary entry: the block's or the
// item's "name" field. "" when the id names nothing this build knows (the
// serializer still writes the entry; the reader resolves it to the placeholder).
[[nodiscard]] std::string save_name_for_id(uint32_t id, const BlockRegistry& blocks,
                                           const ItemRegistry& items);

// Resolve a dictionary name to a live id: block name or alias first, then item
// name or alias. `resolved` (when given) is set false when nothing matched --
// the caller then substitutes save_placeholder_id and says so.
[[nodiscard]] BlockID resolve_save_name(const std::string& name, const BlockRegistry& blocks,
                                        const ItemRegistry& items,
                                        bool* resolved = nullptr) noexcept;

// The block an unresolvable saved name lands on: "missing_block" when the data
// files carry it, AIR when they do not (a build without the placeholder keeps
// the old refuse/air behaviour rather than inventing an id).
[[nodiscard]] BlockID save_placeholder_id(const BlockRegistry& blocks) noexcept;

} // namespace VoxelEngine

#endif // FARLANDS_SAVE_NAMES_HPP
