#include "inventory.hpp"
#include "core/crc32.hpp"
#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/save_names.hpp"
#include <cstdio>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace VoxelEngine {

static void put_inventory_body(std::vector<uint8_t>& out, const Inventory& inventory) {
    auto put32 = [&out](uint32_t v) {
        out.push_back(v & 0xFF);
        out.push_back((v >> 8) & 0xFF);
        out.push_back((v >> 16) & 0xFF);
        out.push_back((v >> 24) & 0xFF);
    };

    for (int i = 0; i < Inventory::HOTBAR_SIZE; i++) {
        const InventorySlot& slot = inventory.get_hotbar_slot(i);
        put32(static_cast<uint32_t>(slot.block_id));
        put32(static_cast<uint32_t>(slot.count));
    }
    for (int i = 0; i < Inventory::INVENTORY_SIZE; i++) {
        const InventorySlot& slot = inventory.get_inventory_slot(i);
        put32(static_cast<uint32_t>(slot.block_id));
        put32(static_cast<uint32_t>(slot.count));
    }

    put32(static_cast<uint32_t>(inventory.get_selected_slot()));
}

void serialize_inventory(const Inventory& inventory, std::vector<uint8_t>& out) {
    auto put32 = [&out](uint32_t v) {
        out.push_back(v & 0xFF);
        out.push_back((v >> 8) & 0xFF);
        out.push_back((v >> 16) & 0xFF);
        out.push_back((v >> 24) & 0xFF);
    };
    auto put16 = [&out](uint16_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };

    out.clear();
    // Header (magic + version) + dictionary + body + trailing CRC32 over
    // everything before it. The dictionary names each id the slots use, so a
    // reordered data file cannot move a stack onto a different item.
    const BlockRegistry& blocks = BlockRegistry::get_instance();
    const ItemRegistry& items = ItemRegistry::get_instance();
    std::map<uint32_t, std::string> names;
    const auto collect = [&](const InventorySlot& slot) {
        if (slot.block_id != 0 && names.find(slot.block_id) == names.end()) {
            names.emplace(slot.block_id, save_name_for_id(slot.block_id, blocks, items));
        }
    };
    for (int i = 0; i < Inventory::HOTBAR_SIZE; i++) collect(inventory.get_hotbar_slot(i));
    for (int i = 0; i < Inventory::INVENTORY_SIZE; i++) collect(inventory.get_inventory_slot(i));

    out.reserve(12 + names.size() * 8 +
                static_cast<size_t>(Inventory::HOTBAR_SIZE + Inventory::INVENTORY_SIZE + 1) * 4
                + 4);

    put32(INVENTORY_MAGIC);
    put32(INVENTORY_VERSION);
    put32(static_cast<uint32_t>(names.size()));
    for (const auto& entry : names) {
        put32(entry.first);
        put16(static_cast<uint16_t>(entry.second.size()));
        out.insert(out.end(), entry.second.begin(), entry.second.end());
    }
    put_inventory_body(out, inventory);

    put32(crc32(out.data(), out.size()));
}

bool deserialize_inventory(const uint8_t* data, size_t size, Inventory& out_inventory) {
    auto get32 = [](const uint8_t* d, size_t offset) -> uint32_t {
        return static_cast<uint32_t>(d[offset])
             | (static_cast<uint32_t>(d[offset + 1]) << 8)
             | (static_cast<uint32_t>(d[offset + 2]) << 16)
             | (static_cast<uint32_t>(d[offset + 3]) << 24);
    };
    auto get16 = [](const uint8_t* d) -> uint32_t {
        return static_cast<uint32_t>(d[0]) | (static_cast<uint32_t>(d[1]) << 8);
    };

    // Each slot is TWO u32s (id and count), so the body is 2×4 bytes per slot
    // plus the one selection u32. v1 has no trailer; v2 adds the 4-byte CRC32;
    // v3 puts a name dictionary between the version and the body and keeps the
    // v2 trailer.
    constexpr size_t body_size =
        (Inventory::HOTBAR_SIZE + Inventory::INVENTORY_SIZE) * 2 * 4 + 4;
    constexpr size_t v1_size = 8 + body_size;
    if (data == nullptr || size < v1_size) return false;
    if (get32(data, 0) != INVENTORY_MAGIC) return false;

    const uint32_t version = get32(data, 4);
    if (version != INVENTORY_VERSION && version != INVENTORY_VERSION_V2
        && version != INVENTORY_VERSION_V1) {
        // A version from a build newer than this one: refused, like an edit map
        // from the future, rather than read as whatever its bytes happen to mean.
        return false;
    }

    // The registries are the range check, and BOTH of them: an id is valid if it
    // names a block this session registered OR an item it registered. Items are
    // not an edge case here - the torch, the buckets, the ingot, the hammers and
    // the wand all live in hotbar slots, in the id space above FIRST_ITEM_ID, and
    // the loader in player_controller has always accepted them. Checking against
    // the block count alone would refuse the entire file for a player carrying
    // one torch, which is the ordinary save, not a corrupt one.
    //
    // An id outside both is a save from a different build, and the whole file is
    // refused (the edit-map decoder set the precedent) rather than handing an
    // out-of-range id to the hotbar. Counts outside 0..64 become an empty slot,
    // the same choice: a corrupt count has no honest reading, and inventing a
    // full stack of something is worse than dropping it.
    const BlockRegistry& blocks = BlockRegistry::get_instance();
    const ItemRegistry& items = ItemRegistry::get_instance();
    const size_t registered_count = blocks.get_count();
    auto is_known_id = [&](uint32_t id) {
        return id < registered_count || items.is_item(static_cast<BlockID>(id));
    };
    auto sanitize_count = [](uint32_t raw) -> int {
        return raw > 64 ? 0 : static_cast<int>(raw);
    };

    size_t pos = 8;
    // v3's dictionary: each used id once, named. Every nonzero slot id must be a
    // key -- one that is not is a file this build did not write.
    std::unordered_map<uint32_t, BlockID> translate;
    if (version == INVENTORY_VERSION) {
        if (size < pos + 4) return false;
        const uint32_t dict_count = get32(data, pos);
        pos += 4;
        const BlockID placeholder = save_placeholder_id(blocks);
        std::vector<std::string> unresolved;
        for (uint32_t i = 0; i < dict_count; ++i) {
            if (pos + 6 > size) return false;
            const uint32_t old_id = get32(data, pos);
            const uint32_t name_len = get16(data + pos + 4);
            pos += 6;
            if (pos + name_len > size) return false;
            const std::string name(reinterpret_cast<const char*>(data + pos), name_len);
            pos += name_len;
            bool resolved = false;
            BlockID live = resolve_save_name(name, blocks, items, &resolved);
            if (!resolved) {
                unresolved.push_back(name);
                live = placeholder;
            }
            translate[old_id] = live;
        }
        if (!unresolved.empty()) {
            std::fprintf(stderr,
                         "WARNING: inventory: %zu saved name(s) unknown to this build; "
                         "using missing_block (first: \"%s\")\n",
                         unresolved.size(), unresolved.front().c_str());
        }
        if (size < pos + body_size + 4) return false;
        const uint32_t stored_crc = get32(data, pos + body_size);
        const uint32_t actual_crc = crc32(data, pos + body_size);
        if (stored_crc != actual_crc) return false;
    } else {
        if (version == INVENTORY_VERSION_V2) {
            if (size < v1_size + 4) return false;
            const uint32_t stored_crc = get32(data, v1_size);
            const uint32_t actual_crc = crc32(data, v1_size);
            if (stored_crc != actual_crc) return false;
        }
    }

    // One slot reader for all three layouts: v3 ids come through the dictionary,
    // older ones are already this build's positional ids.
    auto read_id = [&](uint32_t raw) -> BlockID {
        if (raw == 0) return BlockIDs::AIR;
        if (version == INVENTORY_VERSION) {
            const auto it = translate.find(raw);
            if (it == translate.end()) return BlockIDs::AIR;
            return it->second;
        }
        return static_cast<BlockID>(raw);
    };
    // A v3 id missing from the dictionary is corruption, not an empty slot: the
    // serializer writes every id it uses. Checked while reading, so a hole fails
    // the file the same way an unknown legacy id does.
    auto dict_miss = [&](uint32_t raw) {
        return version == INVENTORY_VERSION && raw != 0 && translate.count(raw) == 0;
    };

    out_inventory.clear();
    for (int i = 0; i < Inventory::HOTBAR_SIZE; i++) {
        const uint32_t id = get32(data, pos);
        if (version == INVENTORY_VERSION) {
            if (dict_miss(id)) return false;
        } else if (!is_known_id(id)) {
            return false;
        }
        out_inventory.set_hotbar_slot(i, read_id(id), sanitize_count(get32(data, pos + 4)));
        pos += 8;
    }
    for (int i = 0; i < Inventory::INVENTORY_SIZE; i++) {
        const uint32_t id = get32(data, pos);
        if (version == INVENTORY_VERSION) {
            if (dict_miss(id)) return false;
        } else if (!is_known_id(id)) {
            return false;
        }
        out_inventory.set_inventory_slot(i, read_id(id), sanitize_count(get32(data, pos + 4)));
        pos += 8;
    }
    const uint32_t selection = get32(data, pos);
    if (selection >= Inventory::HOTBAR_SIZE) {
        // Out of range here means the file is not something this build wrote;
        // silently keeping the default selection would report success for a
        // half-applied load. clear() already ran, so returning false leaves
        // the caller an empty inventory — the same shape the edit-map
        // recovery path leaves.
        return false;
    }
    out_inventory.select_slot(static_cast<int>(selection));
    return true;
}

} // namespace VoxelEngine
