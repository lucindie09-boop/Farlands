// The headless demos the edit path carries: `--mine-demo` and `--kit-demo`. Split out of
// `vk_edit.cpp` at the 500-line cap, along the responsibility the split should follow: that file
// aims and edits, and this one prints what a block or an item is with no window, no GPU and no
// frame.

#include "src/client/player/vk_edit.hpp"

#include "core/block_types.hpp"
#include "core/item_pose_table.hpp"
#include "core/item_registry.hpp"
#include "core/item_use.hpp"
#include "core/mining.hpp"
#include "core/mining_progress.hpp"
#include "src/client/render/vk_blocks.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {

void run_mine_demo(const char* block_name, const char* tool_name, int32_t ticks) {
    // The game's own tables, read the way the frame loop reads them: the block file through
    // `vk_blocks.cpp`, the items through the registry. A name that does not resolve is a
    // typo, and saying which one is the whole point of a demo nobody can click.
    detail::load_block_table();
    std::ifstream items_file("data/items.json", std::ios::binary);
    std::ostringstream items_text;
    items_text << items_file.rdbuf();
    std::string items_error;
    if (!items_file || !VoxelEngine::ItemRegistry::get_instance().load_from_json(items_text.str(),
                                                                                &items_error)) {
        std::printf("[v1] mine-demo: items.json not read (%s), so every tool is bare-hand "
                    "speed\n",
                    items_error.c_str());
    }
    VoxelEngine::BlockRegistry& blocks = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockID block = blocks.get_block_id_by_name(block_name);
    if (block == VoxelEngine::BlockIDs::AIR) {
        std::printf("[v1] mine-demo: no block named '%s' in data/block_definitions.json\n",
                    block_name);
        std::fflush(stdout);
        return;
    }
    VoxelEngine::BlockID held = VoxelEngine::BlockIDs::AIR;
    const VoxelEngine::ItemToolStats* tool = nullptr;
    if (tool_name != nullptr && tool_name[0] != '\0') {
        held = VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(tool_name);
        tool = held != VoxelEngine::BlockIDs::AIR
                   ? VoxelEngine::ItemRegistry::get_instance().get_item_tool(held)
                   : nullptr;
        if (tool == nullptr || !tool->is_tool()) {
            std::printf("[v1] mine-demo: '%s' is not a tool in data/items.json, holding nothing\n",
                        tool_name);
            tool = nullptr;
            held = VoxelEngine::BlockIDs::AIR;
        }
    }
    const VoxelEngine::BlockType& type = blocks.get_block(block);
    const float speed = VoxelEngine::mining_speed_multiplier(block, held);
    const std::string tool_class = tool != nullptr ? tool->tool_class : std::string("hand");
    std::printf("[v1] mine-demo: %s (hardness %.2f, tool %s, speed %.2f), %d ticks at 60 Hz\n",
                block_name, static_cast<double>(type.hardness), tool_class.c_str(),
                static_cast<double>(speed), ticks);
    if (!(type.hardness > 0.0f)) {
        std::printf("[v1] mine-demo: %s is unbreakable, nothing happens\n", block_name);
        std::fflush(stdout);
        return;
    }
    VoxelEngine::MiningState mining;
    bool broke = false;
    int32_t tick = 0;
    for (; tick < ticks; ++tick) {
        const VoxelEngine::MiningStep step =
            VoxelEngine::mine_tick(mining, 1.0f / 60.0f, type.hardness, speed, true, true);
        std::printf("[v1] mine-demo: tick %d stage %d/%d progress %.3f\n", tick + 1,
                    step.stage + 1, VoxelEngine::kBreakStages,
                    static_cast<double>(mining.progress));
        if (step.broke) {
            broke = true;
            ++tick;
            break;
        }
    }
    const VoxelEngine::BlockDrop drop = VoxelEngine::resolve_block_drop(block, held);
    std::printf("[v1] mine-demo: %s after %d ticks (%.3f s), expected %.3f s; drop %d x%d\n",
                broke ? "BROKE" : "held", tick, static_cast<double>(tick) / 60.0,
                static_cast<double>(VoxelEngine::break_seconds(type.hardness, speed)),
                static_cast<int>(drop.id), drop.count);
    std::fflush(stdout);
}

void run_kit_demo(const char* item_name) {
    detail::load_block_table();
    VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    std::ifstream items_file("data/items.json", std::ios::binary);
    std::ostringstream items_text;
    items_text << items_file.rdbuf();
    std::string items_error;
    if (!items_file || !items.load_from_json(items_text.str(), &items_error)) {
        std::printf("[v1] kit: items.json not read (%s)\n", items_error.c_str());
        std::fflush(stdout);
        return;
    }
    VoxelEngine::ItemPoseTable poses;
    std::string pose_error;
    (void)poses.load_from_json(items_text.str(), &pose_error);
    const VoxelEngine::BlockID id = items.get_item_id_by_name(item_name);
    if (id == VoxelEngine::BlockIDs::AIR) {
        std::printf("[v1] kit: no item named '%s' in data/items.json\n", item_name);
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] kit: %s id %d\n", item_name, static_cast<int>(id));
    const VoxelEngine::ItemUseAction* use = items.get_item_use(id);
    if (use != nullptr && use->has_use()) {
        std::printf("[v1] kit: use %s, %s\n", VoxelEngine::use_description(*use),
                    VoxelEngine::use_is_supported(*use) ? "carried out by V1"
                                                        : "not ported to V1");
        if (VoxelEngine::use_places_block(*use)) {
            const VoxelEngine::BlockType& placed = VoxelEngine::BlockRegistry::get_instance()
                                                       .get_block(VoxelEngine::use_block(*use));
            std::printf("[v1] kit: pours %s\n", placed.name != nullptr ? placed.name : "?");
        }
    } else {
        std::printf("[v1] kit: no use action\n");
    }
    const VoxelEngine::ItemToolStats* tool = items.get_item_tool(id);
    if (tool != nullptr && tool->is_tool()) {
        std::printf("[v1] kit: tool %s, tier %d, speed %.1f\n", tool->tool_class.c_str(),
                    tool->tier, static_cast<double>(tool->speed));
    } else {
        std::printf("[v1] kit: not a tool\n");
    }
    const char* pose = VoxelEngine::pose_name(poses.pose_for_id(id));
    std::printf("[v1] kit: pose %s\n", pose[0] != '\0' ? pose : "none");
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
