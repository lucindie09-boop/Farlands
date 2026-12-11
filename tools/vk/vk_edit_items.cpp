// The two item-table helpers of the edit path, out of vk_edit.cpp at the 500-line cap.
// See vk_edit.hpp: the bucket's fill and the item table the frame loop's `use` needs.

#include "tools/vk/vk_edit.hpp"

#include "core/bucket_fill.hpp"
#include "core/item_registry.hpp"
#include "world/block_editor.hpp"

#include <fstream>
#include <sstream>

namespace vk1 {
namespace detail {

FillOutcome fill_bucket(VoxelEngine::BlockEditor& editor, const AimResult& aim) {
    FillOutcome outcome;
    if (!aim.hit) return outcome;
    const VoxelEngine::BlockType& block =
        VoxelEngine::BlockRegistry::get_instance().get_block_fast(
            static_cast<VoxelEngine::BlockID>(aim.block_id));
    const char* filled = farlands::bucket::fill_item_for(block.name);
    if (filled == nullptr) return outcome;
    outcome.ok = true;
    outcome.item = filled;
    outcome.liquid_name = block.name;
    outcome.liquid_id = aim.block_id;
    outcome.x = static_cast<int32_t>(aim.position.x);
    outcome.y = static_cast<int32_t>(aim.position.y);
    outcome.z = static_cast<int32_t>(aim.position.z);
    // The source becomes air through the editor's own write, then the bucket names what it
    // holds. Air is what the game's fill leaves behind; a still block is not poured back.
    editor.place_block(outcome.x, outcome.y, outcome.z, VoxelEngine::BlockIDs::AIR);
    return outcome;
}

bool ensure_item_table(std::string& error) {
    static bool loaded = false;
    static std::string kept;
    if (loaded) {
        error = kept;
        return kept.empty();
    }
    loaded = true;
    if (VoxelEngine::ItemRegistry::get_instance().get_item_count() > 0) return true;
    std::ifstream file("data/items.json", std::ios::binary);
    if (!file) {
        kept = "cannot read data/items.json";
        error = kept;
        return false;
    }
    std::ostringstream text;
    text << file.rdbuf();
    std::string items_error;
    if (!VoxelEngine::ItemRegistry::get_instance().load_from_json(text.str(), &items_error)) {
        kept = items_error;
        error = kept;
        return false;
    }
    return true;
}

} // namespace detail
} // namespace vk1
