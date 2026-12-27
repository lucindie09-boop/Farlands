#ifndef FARLANDS_INVENTORY_HPP
#define FARLANDS_INVENTORY_HPP

#include "core/block_types.hpp"
#include <array>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace VoxelEngine {

struct InventorySlot {
    BlockID block_id = 0;
    int count = 0;
    
    bool is_empty() const { return block_id == 0 || count <= 0; }
};

class Inventory {
public:
    static constexpr int HOTBAR_SIZE = 9;
    static constexpr int INVENTORY_SIZE = 27; // 3 rows of 9 slots
    
    Inventory();
    
    // Add blocks to inventory (prefer hotbar, then main inventory)
    bool add_block(BlockID block_id, int count = 1);
    
    // Check if inventory can accept blocks
    bool can_add_block(BlockID block_id, int count = 1) const;
    
    // Consume blocks from inventory (prefer selected slot, then hotbar, then main inventory)
    bool consume_block(BlockID block_id, int count = 1);
    
    // Get total count of a block type across all slots
    int get_total_count(BlockID block_id) const;
    
    // Hotbar operations
    BlockID get_selected_block() const;
    int get_selected_count() const;
    void select_slot(int slot);
    int get_selected_slot() const { return selected_hotbar_slot_; }
    const InventorySlot& get_hotbar_slot(int slot) const;
    void set_hotbar_slot(int slot, BlockID block_id, int count);
    
    // Inventory operations
    const InventorySlot& get_inventory_slot(int slot) const;
    void set_inventory_slot(int slot, BlockID block_id, int count);
    
    // Clear all slots
    void clear();
    
private:
    std::array<InventorySlot, HOTBAR_SIZE> hotbar_;
    std::array<InventorySlot, INVENTORY_SIZE> inventory_;
    int selected_hotbar_slot_ = 0;
    
    // Helper: try to consume from a specific slot array
    int consume_from_slots(std::array<InventorySlot, HOTBAR_SIZE>& slots, BlockID block_id, int count);
    int consume_from_slots(std::array<InventorySlot, INVENTORY_SIZE>& slots, BlockID block_id, int count);
};

// -------------------------------------------------------------------------
// INVE binary persistence. Format v3 (v1 and v2 read for compatibility):
//   v1/v2: [magic:u32=0x494E5645 "INVE"][version:u32]
//          [hotbar HOTBAR_SIZE×2:u32][inventory INVENTORY_SIZE×2:u32]
//          [selected_slot:u32]  (v2 appends [crc32:u32] over all before it)
//   v3:    [magic][version=3][dict_count:u32]
//          [old_id:u32][name_len:u16][name utf8] x dict_count
//          [slots as v2][selected_slot:u32][crc32:u32]
//          The dictionary maps each used slot id to the block or item NAME it
//          was registered under (core/save_names.hpp): a save survives the data
//          files being reordered because the name, not the position, is what
//          the file remembers. v3's crc32 covers every byte before it, as v2's.
// All integers little-endian. Pure shared logic so ChunkWorld (Godot
// FileAccess orchestration) and tests encode/decode identically. The decoder
// validates like deserialize_edit_map does: a slot id must name a block OR an
// item this session registered (items are held in slots too, in the id space
// above ItemRegistry::FIRST_ITEM_ID), a count outside 0..64 becomes an empty
// slot, and a selection outside the hotbar refuses the file instead of silently
// ignoring the field — a load that half-applied and reported success would be
// worse than one that fell back to the default inventory.
// -------------------------------------------------------------------------
constexpr uint32_t INVENTORY_MAGIC = 0x494E5645; // "INVE"
constexpr uint32_t INVENTORY_VERSION = 3;
// The layout versions the previous builds wrote, still readable.
constexpr uint32_t INVENTORY_VERSION_V2 = 2;
constexpr uint32_t INVENTORY_VERSION_V1 = 1;

void serialize_inventory(const Inventory& inventory, std::vector<uint8_t>& out);

bool deserialize_inventory(const uint8_t* data, size_t size, Inventory& out_inventory);

} // namespace VoxelEngine

#endif // FARLANDS_INVENTORY_HPP
