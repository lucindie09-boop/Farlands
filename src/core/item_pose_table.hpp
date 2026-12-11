#ifndef FARLANDS_CORE_ITEM_POSE_TABLE_HPP
#define FARLANDS_CORE_ITEM_POSE_TABLE_HPP

// The engine-free reader of `data/items.json`'s optional `pose` field: the one claim about an
// item's ART that both hands obey -- where the first-person viewmodel rests it, and how the
// third-person hand turns and seats it.
//
// The rule is the game's (`godot_bindings/item_poses.cpp`): entries are matched by NAME, not by
// id, because item ids are positional and shift when an entry is inserted; the pose is
// upper-cased on read, because both consumers compare against "ITEM2"; and an item that names
// no pose is `kNone`, not an error. Blocks are never posed: an id below the item space answers
// `kNone` without asking the file.

#include "core/block_types.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace VoxelEngine {

// The three resting poses the game defines, plus "no pose named".
enum class ItemPose : uint8_t {
    kNone = 0,
    kItem,
    kItem2,
    kItem3,
};

// The file's own spelling, upper-cased: "" for kNone, "ITEM", "ITEM2", "ITEM3".
[[nodiscard]] const char* pose_name(ItemPose pose) noexcept;

class ItemPoseTable {
public:
    // Parses a whole items.json document. A malformed document returns false with `error` set
    // and changes nothing; a document with no `items` list is an empty table, which is true.
    [[nodiscard]] bool load_from_json(std::string_view text, std::string* error = nullptr);

    // Case-insensitive: the file's "item2" and the rule's "ITEM2" are the same pose.
    [[nodiscard]] ItemPose pose_for_name(std::string_view name) const;

    // The pose an id names, or kNone for a block, an unknown id, or an unposed item.
    [[nodiscard]] ItemPose pose_for_id(BlockID id) const;

    [[nodiscard]] int32_t size() const noexcept {
        return static_cast<int32_t>(poses_.size());
    }

    void clear() noexcept { poses_.clear(); }

private:
    // Upper-cased item name -> pose.
    std::unordered_map<std::string, ItemPose> poses_;
};

} // namespace VoxelEngine

#endif // FARLANDS_CORE_ITEM_POSE_TABLE_HPP
