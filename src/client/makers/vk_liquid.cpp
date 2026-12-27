// Liquid art in V1. See vk_liquid.hpp.

#include "src/client/makers/vk_liquid.hpp"

#include "core/bucket_fill.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"
#include "core/block_table.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/render/vk_scene.hpp"
#include "world/block_editor.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

bool run_fill_demo(VoxelEngine::BlockEditor& editor, const Camera& camera,
                   VoxelEngine::Inventory& inventory) {
    VoxelEngine::load_block_table();
    const AimResult aim = aim_at_blocks(editor, camera, kReach);
    if (!aim.hit) {
        std::printf("[v1] fill demo: no block under the crosshair\n");
        return false;
    }
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockID water = registry.get_block_id_by_name("water");
    const int32_t x = static_cast<int32_t>(aim.place_position.x);
    const int32_t y = static_cast<int32_t>(aim.place_position.y);
    const int32_t z = static_cast<int32_t>(aim.place_position.z);
    editor.place_block(x, y, z, water);
    std::printf("[v1] fill demo: poured water at %d,%d,%d\n", x, y, z);
    // The fill itself: the aimed cell is now a source, so the same call a right click
    // with the empty bucket makes empties it and names the bucket.
    AimResult at = aim;
    at.position = farlands::Vec3{static_cast<float>(x), static_cast<float>(y),
                                 static_cast<float>(z)};
    at.block_id = static_cast<int>(water);
    const FillOutcome fill = fill_bucket(editor, at, inventory);
    if (!fill.ok) {
        std::printf("[v1] fill demo: the poured cell is not a fillable source\n");
        return false;
    }
    apply_bucket_fill(inventory,
                      static_cast<VoxelEngine::BlockID>(fill.item_id));
    std::printf("[v1] fill demo: emptied %s at %d,%d,%d, %s in hand\n", fill.liquid_name,
                fill.x, fill.y, fill.z, fill.item);
    return true;
}

} // namespace detail
} // namespace vk1
