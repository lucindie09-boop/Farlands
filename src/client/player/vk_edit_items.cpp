// The two item-table helpers of the edit path, out of vk_edit.cpp at the 500-line cap.
// See vk_edit.hpp: the bucket's fill and the item table the frame loop's `use` needs.

#include "src/client/player/vk_edit.hpp"

#include "core/block_properties.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"
#include "world/block_editor.hpp"

#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {

FillOutcome fill_bucket(VoxelEngine::BlockEditor& editor, const AimResult& aim,
                        VoxelEngine::Inventory& inventory) {
    FillOutcome outcome;
    if (!aim.hit) return outcome;
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    // A source a bucket can take, the game's own rule (`player_controller_place.cpp`'s
    // `pickable_at`): a fluid state at depth 0 that is not the falling column -- runoff
    // and falls are full strength but they are not sources, and generated ocean water is
    // not a fluid state at all. Two cells can be the one under the crosshair: the hit
    // cell itself, or the free cell in front of the face it struck when the ray crosses
    // a pool's surface and lands on the floor under it.
    const VoxelEngine::BlockType* source = nullptr;
    VoxelEngine::BlockID source_id = VoxelEngine::BlockIDs::AIR;
    int32_t sx = 0, sy = 0, sz = 0;
    const auto pickable = [&](const farlands::Vec3& pos, int32_t& x, int32_t& y,
                              int32_t& z) -> const VoxelEngine::BlockType* {
        x = static_cast<int32_t>(std::floor(pos.x));
        y = static_cast<int32_t>(std::floor(pos.y));
        z = static_cast<int32_t>(std::floor(pos.z));
        const int raw = editor.query_block(x, y, z);
        if (raw <= 0) return nullptr;
        const auto id = static_cast<VoxelEngine::BlockID>(raw);
        const VoxelEngine::BlockType& type = registry.get_block_fast(id);
        if (!type.is_fluid_state() || type.fluid_depth != 0 || type.fluid_falling) {
            return nullptr;
        }
        source_id = id;
        return &type;
    };
    if (const VoxelEngine::BlockType* hit =
            pickable(aim.position, sx, sy, sz)) {
        source = hit;
    } else if (const VoxelEngine::BlockType* front =
                   pickable(aim.place_position, sx, sy, sz)) {
        source = front;
    } else {
        return outcome;
    }
    // What the empty container becomes, by the fluid's KIND and not its block name, so the
    // mapping stays in data: `water` -> `water_bucket`. No matching item means there is
    // nothing to hand back, so the pickup is refused rather than spilling the fluid -- and
    // refused BEFORE the cell is emptied, as the game does.
    std::string filled_name(VoxelEngine::fluid_kind_name(source->fluid_kind));
    filled_name += "_bucket";
    const VoxelEngine::BlockID item =
        VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(filled_name.c_str());
    if (item == VoxelEngine::BlockIDs::AIR) return outcome;
    // Room for the swap first: emptying the cell and only then discovering the filled
    // bucket does not fit would lose the fluid.
    const int slot = inventory.get_selected_slot();
    const VoxelEngine::InventorySlot& held = inventory.get_hotbar_slot(slot);
    if (held.count > 1 && !inventory.can_add_block(item, 1)) return outcome;
    // The source becomes air through the editor's own write, which notifies the fluid
    // simulation: the neighbours wake and settle, so a gap in a stream is filled back in
    // by the water around it.
    editor.place_block(sx, sy, sz, VoxelEngine::BlockIDs::AIR);
    outcome.ok = true;
    outcome.item = VoxelEngine::ItemRegistry::get_instance().get_item_name(item);
    outcome.item_id = static_cast<int32_t>(item);
    outcome.liquid_name = source->name;
    outcome.liquid_id = static_cast<int32_t>(source_id);
    outcome.x = sx;
    outcome.y = sy;
    outcome.z = sz;
    return outcome;
}

// The game's swap (`fill_bucket_at_aim`'s tail): a stack of more than one empty bucket
// gives one back and the filled one joins the pack through `add_block`; a single bucket
// IS the filled one, so the slot is simply rewritten.
void apply_bucket_fill(VoxelEngine::Inventory& inventory, VoxelEngine::BlockID filled) {
    if (filled == VoxelEngine::BlockIDs::AIR) return;
    const int slot = inventory.get_selected_slot();
    const VoxelEngine::InventorySlot held = inventory.get_hotbar_slot(slot);
    if (held.count > 1) {
        inventory.set_hotbar_slot(slot, held.block_id, held.count - 1);
        inventory.add_block(filled, 1);
    } else {
        inventory.set_hotbar_slot(slot, filled, 1);
    }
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
