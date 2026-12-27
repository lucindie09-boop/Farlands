#ifndef FARLANDS_EDIT_MAP_HPP
#define FARLANDS_EDIT_MAP_HPP

#include "core/chunk_coords.hpp"
#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace farlands {
class Platform;
}

namespace VoxelEngine {

// Forward declaration
class BlockRegistry;

// Edit map format: sparse per-chunk block edits
// Key: packed local coordinate (EDIT_COORD_BITS an axis) in one uint32_t
// Value: block ID (uint16_t)
//
// The key is packed in the chunk's own width, and the file follows it: 32 needs
// five bits an axis (15, which fits the v1 entry's u16 coordinate field), 64
// needs six (18, which does not), so the field widens to u32 and the version
// goes to 2. A build reads the version it writes and rejects the other, which is
// the same rule as the world itself: edits do not cross chunk sizes
// (docs/debugging.md section 2c). A v2 file read as v1 would put every edit in
// the wrong cell, so the version check is what makes the wider layout safe.
constexpr int32_t EDIT_COORD_BITS = (CHUNK_WIDTH <= 32) ? 5 : 6;
static_assert(CHUNK_WIDTH <= (1 << EDIT_COORD_BITS),
              "a local coordinate must fit the bits this file packs it in");
constexpr uint32_t EDIT_COORD_MASK = (uint32_t{1} << EDIT_COORD_BITS) - 1;
constexpr int32_t EDIT_COORD_FIELD_BYTES = (EDIT_COORD_BITS <= 5) ? 2 : 4;
// Two layouts per field width. The legacy one (1 at 5 bits, 2 at 6) stores the
// positional block id straight into the body; the named one (3 at 5 bits, 4 at
// 6) keeps the same body but adds a dictionary between header and body that maps
// each used id to the block or item NAME it was registered under, so a save
// survives content being reordered in the data files (see core/save_names.hpp).
// A build reads the two versions of its own width and rejects the other width,
// the same rule as before: edits do not cross chunk sizes.
constexpr uint32_t EDIT_MAP_VERSION_LEGACY = (EDIT_COORD_FIELD_BYTES == 2) ? 1 : 2;
constexpr uint32_t EDIT_MAP_VERSION = (EDIT_COORD_FIELD_BYTES == 2) ? 3 : 4;

struct EditMap {
    std::unordered_map<uint32_t, BlockID> edits;

    // Pack local coordinates into the chunk's key
    static inline uint32_t pack_coord(int32_t local_x, int32_t local_y, int32_t local_z) {
        return (static_cast<uint32_t>(local_x) & EDIT_COORD_MASK) |
               ((static_cast<uint32_t>(local_y) & EDIT_COORD_MASK) << EDIT_COORD_BITS) |
               ((static_cast<uint32_t>(local_z) & EDIT_COORD_MASK) << (2 * EDIT_COORD_BITS));
    }

    // Unpack local coordinates from a key
    static inline void unpack_coord(uint32_t key, int32_t& local_x, int32_t& local_y, int32_t& local_z) {
        local_x = static_cast<int32_t>(key & EDIT_COORD_MASK);
        local_y = static_cast<int32_t>((key >> EDIT_COORD_BITS) & EDIT_COORD_MASK);
        local_z = static_cast<int32_t>((key >> (2 * EDIT_COORD_BITS)) & EDIT_COORD_MASK);
    }

    // Add or update an edit at the given local coordinates (last-write-wins)
    inline void set_block(int32_t local_x, int32_t local_y, int32_t local_z, BlockID block_id) {
        uint32_t key = pack_coord(local_x, local_y, local_z);
        edits[key] = block_id;
    }

    // Remove an edit (revert to generated terrain)
    inline void remove_block(int32_t local_x, int32_t local_y, int32_t local_z) {
        uint32_t key = pack_coord(local_x, local_y, local_z);
        edits.erase(key);
    }

    // Check if there's an edit at the given coordinates
    inline bool has_edit(int32_t local_x, int32_t local_y, int32_t local_z) const {
        uint32_t key = pack_coord(local_x, local_y, local_z);
        return edits.find(key) != edits.end();
    }

    // Get the edited block ID, or default if not edited
    inline BlockID get_block(int32_t local_x, int32_t local_y, int32_t local_z, BlockID default_id) const {
        uint32_t key = pack_coord(local_x, local_y, local_z);
        auto it = edits.find(key);
        if (it != edits.end()) {
            return it->second;
        }
        return default_id;
    }

    // Check if the edit map is empty
    inline bool empty() const {
        return edits.empty();
    }

    // Clear all edits
    inline void clear() {
        edits.clear();
    }

    // Get the number of edits
    inline size_t size() const {
        return edits.size();
    }
};

// Serialization formats for edit maps:
// Legacy:  Header: [version:u32][count:u32][crc32:u32]
//          Body: [coord_packed:u16|u32][block_id:u16] x count
// Named:   Header: [version:u32][count:u32][dict_count:u32][crc32:u32]
//          Dict:  [old_id:u16][name_len:u16][name utf8] x dict_count
//          Body:  [coord_packed:u16|u32][old_id:u16] x count
//          (crc32 covers the dictionary and the body)

// Serialize an edit map to a byte buffer. The registries name the ids the
// dictionary carries; the singletons are the default because every caller in
// the game and the tests resolves against the same loaded data files.
void serialize_edit_map(const EditMap& edit_map, std::vector<uint8_t>& out,
                        const BlockRegistry& blocks = BlockRegistry::get_instance(),
                        const ItemRegistry& items = ItemRegistry::get_instance());

// Deserialize an edit map from a byte buffer, both layouts this build's chunk
// width writes. Returns true on success, false if the buffer is malformed, CRC
// mismatch, a version this build does not read, or (legacy layout) block IDs
// not registered in the current session. In the named layout a name nothing
// resolves becomes the missing_block placeholder rather than failing the file.
bool deserialize_edit_map(const uint8_t* data, size_t size, EditMap& out_edit_map,
                          const BlockRegistry& registry,
                          const ItemRegistry& items = ItemRegistry::get_instance());

class ChunkData;

// Apply every entry in an edit map to a chunk (last-write-wins over generated
// terrain) and recompute section flags / fully-solid masks. Pure shared logic
// so ChunkWorld::apply_edit_map_to_chunk (which owns the map lookup + mutex)
// and tests apply edits identically.
void apply_edit_map_to_chunk(const EditMap& edit_map, ChunkData& chunk_data);

// Save an edit map to `path`: an empty map removes both copies; otherwise the
// bytes are staged and flushed before the previous primary is rotated to `.bak`
// (only when keep_backup is true). Returns false when any step fails.
[[nodiscard]] bool save_edit_map_to_file(farlands::Platform& platform, std::string_view path,
                                         const EditMap& edit_map, bool keep_backup,
                                         const BlockRegistry& blocks = BlockRegistry::get_instance(),
                                         const ItemRegistry& items = ItemRegistry::get_instance());

// Load an edit map from `path` with `<path>.bak` as the fallback. When the
// backup wins, the primary is rewritten from it with keep_backup=false, so the
// good backup stays in place until the new primary lands.
bool load_edit_map_from_file(farlands::Platform& platform, std::string_view path,
                             EditMap& out_edit_map, const BlockRegistry& registry,
                             const ItemRegistry& items = ItemRegistry::get_instance());

// Outcome of recovering an edit map from the atomic on-disk layout
// (.edit primary + .bak backup produced by the .tmp -> .bak -> target write).
struct EditMapRecovery {
    bool recovered = false;  // true if any candidate deserialized
    bool used_backup = false; // true if the .edit was missing/corrupt and .bak won
};

// Decode the best available edit map given the raw .edit (primary) and .bak
// (backup) bytes. An empty buffer means "file missing". The primary is tried
// first (newest data); if it is missing or rejects (bad header, CRC mismatch,
// truncated, unknown block IDs), the backup is tried — this recoverable
// snapshot is what survives a crash between the two renames in the write
// pattern (see ChunkWorld::write_edit_map_file_locked). On failure out_edit_map
// is left empty. Pure shared logic: ChunkWorld::load_edit_map_from_disk and
// the crash-recovery tests call this.
EditMapRecovery recover_edit_map(const std::vector<uint8_t>& primary,
                                 const std::vector<uint8_t>& backup,
                                 EditMap& out_edit_map,
                                 const BlockRegistry& registry,
                                 const ItemRegistry& items = ItemRegistry::get_instance());

} // namespace VoxelEngine

#endif // FARLANDS_EDIT_MAP_HPP
