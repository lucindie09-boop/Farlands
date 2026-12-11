#include "core/item_use.hpp"

namespace VoxelEngine {

bool use_places_block(const ItemUseAction& action) noexcept {
    return action.is_pour() && action.block != BlockIDs::AIR;
}

BlockID use_block(const ItemUseAction& action) noexcept {
    return use_places_block(action) ? action.block : BlockIDs::AIR;
}

const char* use_description(const ItemUseAction& action) noexcept {
    return action.kind.empty() ? "none" : action.kind.c_str();
}

bool use_is_supported(const ItemUseAction& action) noexcept {
    return action.is_pour();
}

} // namespace VoxelEngine
