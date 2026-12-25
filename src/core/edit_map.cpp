#include "core/edit_map.hpp"
#include "core/base_types.hpp"
#include "core/crc32.hpp"
#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/platform.hpp"
#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

namespace VoxelEngine {

void serialize_edit_map(const EditMap& edit_map, std::vector<uint8_t>& out) {
    out.clear();
    
    // Body: the packed key (EDIT_COORD_FIELD_BYTES) then the block id (2 bytes).
    const size_t entry_size = static_cast<size_t>(EDIT_COORD_FIELD_BYTES) + 2;
    size_t body_size = edit_map.size() * entry_size;
    
    // Reserve space for header (12 bytes) + body
    out.reserve(12 + body_size);
    
    // Write header placeholder (we'll fill in CRC after writing body)
    out.resize(12);
    
    // Write body in key order. `edits` is an unordered_map, so iteration order is
    // an implementation detail: a map rebuilt by deserialization holds the same
    // edits in a different order, and a recovery rewrite must still produce the
    // same bytes or the CRC churns for no reason.
    std::vector<std::pair<uint32_t, BlockID>> entries;
    entries.reserve(edit_map.size());
    for (const auto& entry : edit_map.edits) {
        entries.emplace_back(entry.first, entry.second);
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& entry : entries) {
        const uint32_t packed_coord = entry.first;
        const uint16_t block_id = static_cast<uint16_t>(entry.second);

        // Packed coordinate: 2 bytes at a 32 chunk, 4 at 64
        for (int32_t byte = 0; byte < EDIT_COORD_FIELD_BYTES; ++byte) {
            out.push_back(static_cast<uint8_t>((packed_coord >> (8 * byte)) & 0xFF));
        }

        // Block ID
        out.push_back(block_id & 0xFF);
        out.push_back((block_id >> 8) & 0xFF);
    }
    
    // Calculate CRC32 of the body
    uint32_t crc = crc32(out.data() + 12, body_size);
    
    // Fill in header
    size_t pos = 0;
    // Version
    out[pos++] = EDIT_MAP_VERSION & 0xFF;
    out[pos++] = (EDIT_MAP_VERSION >> 8) & 0xFF;
    out[pos++] = (EDIT_MAP_VERSION >> 16) & 0xFF;
    out[pos++] = (EDIT_MAP_VERSION >> 24) & 0xFF;
    
    // Count
    uint32_t count = static_cast<uint32_t>(edit_map.size());
    out[pos++] = count & 0xFF;
    out[pos++] = (count >> 8) & 0xFF;
    out[pos++] = (count >> 16) & 0xFF;
    out[pos++] = (count >> 24) & 0xFF;
    
    // CRC32
    out[pos++] = crc & 0xFF;
    out[pos++] = (crc >> 8) & 0xFF;
    out[pos++] = (crc >> 16) & 0xFF;
    out[pos++] = (crc >> 24) & 0xFF;
}

bool deserialize_edit_map(const uint8_t* data, size_t size, EditMap& out_edit_map, const BlockRegistry& registry) {
    out_edit_map.clear();

    // Minimum size: header (12 bytes)
    if (size < 12) return false;

    // Read header
    size_t pos = 0;
    uint32_t version = data[pos] | (data[pos + 1] << 8) | (data[pos + 2] << 16) | (data[pos + 3] << 24);
    pos += 4;

    if (version != EDIT_MAP_VERSION) return false;

    uint32_t count = data[pos] | (data[pos + 1] << 8) | (data[pos + 2] << 16) | (data[pos + 3] << 24);
    pos += 4;

    uint32_t expected_crc = data[pos] | (data[pos + 1] << 8) | (data[pos + 2] << 16) | (data[pos + 3] << 24);
    pos += 4;

    // Validate body size
    size_t expected_body_size = static_cast<size_t>(count) * (EDIT_COORD_FIELD_BYTES + 2);
    if (size != 12 + expected_body_size) return false;

    // Validate CRC32
    uint32_t actual_crc = crc32(data + 12, expected_body_size);
    if (actual_crc != expected_crc) return false;

    // Get the actual registered block count for validation
    size_t registered_count = registry.get_count();

    // Read body
    const size_t entry_size = static_cast<size_t>(EDIT_COORD_FIELD_BYTES) + 2;
    for (uint32_t i = 0; i < count; i++) {
        if (pos + entry_size > size) return false;

        uint32_t packed_coord = 0;
        for (int32_t byte = 0; byte < EDIT_COORD_FIELD_BYTES; ++byte) {
            packed_coord |= static_cast<uint32_t>(data[pos]) << (8 * byte);
            ++pos;
        }

        uint16_t block_id = data[pos] | (data[pos + 1] << 8);
        pos += 2;

        // The key is 3 * EDIT_COORD_BITS wide; a bit above that is a cell this
        // build does not have, and reading it as one would move the edit.
        if (packed_coord >> (3 * EDIT_COORD_BITS)) return false;

        // Validate block ID against actual registered count (cross-version save safety)
        // Rejects IDs from newer builds that have more block types than current build
        if (block_id >= registered_count) return false;

        out_edit_map.edits[packed_coord] = static_cast<BlockID>(block_id);
    }

    return true;
}

void apply_edit_map_to_chunk(const EditMap& edit_map, ChunkData& chunk_data) {
    for (const auto& entry : edit_map.edits) {
        int32_t lx, ly, lz;
        EditMap::unpack_coord(entry.first, lx, ly, lz);
        chunk_data.set_block(lx, ly, lz, entry.second);
    }
    chunk_data.compute_section_flags();
    chunk_data.compute_fully_solid();
}

bool save_edit_map_to_file(farlands::Platform& platform, std::string_view path,
                           const EditMap& edit_map, bool keep_backup) {
    const std::string filename(path);

    // An empty edit map removes both copies instead of leaving an empty primary.
    if (edit_map.empty()) {
        const std::string targets[2] = {filename, filename + ".bak"};
        bool ok = true;
        for (const std::string& target : targets) {
            if (platform.stat(target).exists && !platform.remove_file(target)) {
                farlands::active_log_sink()->write(
                    farlands::LogLevel::kError,
                    farlands::format("save: could not remove %s", target.c_str()));
                ok = false;
            }
        }
        return ok;
    }

    std::vector<uint8_t> data;
    serialize_edit_map(edit_map, data);
    if (!farlands::save_atomic_with_backup(platform, filename, data.data(), data.size(),
                                           keep_backup)) {
        farlands::active_log_sink()->write(
            farlands::LogLevel::kError,
            farlands::format("save: write failed: %s", filename.c_str()));
        return false;
    }
    return true;
}

bool load_edit_map_from_file(farlands::Platform& platform, std::string_view path,
                             EditMap& out_edit_map, const BlockRegistry& registry) {
    const std::string filename(path);
    const std::string backup_filename = filename + ".bak";
    std::vector<uint8_t> primary;
    std::vector<uint8_t> backup;
    (void)platform.read_bytes(filename, primary);
    (void)platform.read_bytes(backup_filename, backup);
    if (primary.empty() && backup.empty()) return false;

    EditMapRecovery recovery = recover_edit_map(primary, backup, out_edit_map, registry);
    if (recovery.recovered && recovery.used_backup) {
        // Self-heal the primary from the recovered backup WITHOUT rotating the
        // backup: the good .bak stays until the new primary is in place, so a
        // failed or interrupted write still leaves the backup to load next time.
        (void)save_edit_map_to_file(platform, filename, out_edit_map, false);
    }
    return recovery.recovered;
}

EditMapRecovery recover_edit_map(const std::vector<uint8_t>& primary,
                                 const std::vector<uint8_t>& backup,
                                 EditMap& out_edit_map,
                                 const BlockRegistry& registry) {
    if (!primary.empty() && deserialize_edit_map(primary.data(), primary.size(), out_edit_map, registry)) {
        return EditMapRecovery{true, false};
    }
    if (!backup.empty() && deserialize_edit_map(backup.data(), backup.size(), out_edit_map, registry)) {
        return EditMapRecovery{true, true};
    }
    out_edit_map.clear();
    return EditMapRecovery{false, false};
}

} // namespace VoxelEngine
