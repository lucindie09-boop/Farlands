#include "core/save_names.hpp"

namespace VoxelEngine {

std::string save_name_for_id(uint32_t id, const BlockRegistry& blocks,
                             const ItemRegistry& items) {
    if (id < blocks.get_count()) {
        const char* name = blocks.get_block(static_cast<BlockID>(id)).name;
        if (name != nullptr) {
            return name;
        }
    }
    if (const char* name = items.get_item_name(static_cast<BlockID>(id)); name != nullptr) {
        return name;
    }
    return std::string();
}

BlockID resolve_save_name(const std::string& name, const BlockRegistry& blocks,
                          const ItemRegistry& items, bool* resolved) noexcept {
    bool found = false;
    BlockID id = BlockIDs::AIR;
    // has_*_name, not the id compare: "air" is a real answer at id 0, and id 0
    // is also what a miss returns.
    if (blocks.has_block_name(name.c_str())) {
        id = blocks.get_block_id_by_name(name.c_str());
        found = true;
    } else if (items.has_item_name(name.c_str())) {
        id = items.get_item_id_by_name(name.c_str());
        found = true;
    }
    if (resolved != nullptr) {
        *resolved = found;
    }
    return id;
}

BlockID save_placeholder_id(const BlockRegistry& blocks) noexcept {
    // get_block_id_by_name answers AIR for "air" itself and for anything unknown,
    // so the placeholder is only taken when it names a real registered block.
    const BlockID id = blocks.get_block_id_by_name("missing_block");
    if (id != BlockIDs::AIR && id < blocks.get_count()
        && blocks.get_block(id).name != nullptr
        && std::string_view(blocks.get_block(id).name) == "missing_block") {
        return id;
    }
    return BlockIDs::AIR;
}

} // namespace VoxelEngine
