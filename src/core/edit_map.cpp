#include "core/edit_map.hpp"
#include "core/base_types.hpp"
#include "core/crc32.hpp"
#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/platform.hpp"
#include "core/save_names.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

namespace VoxelEngine {

namespace {

// Named-layout header: version, entry count, dictionary count, crc32 -- 16
// bytes where the legacy layout's is 12. The dictionary sits between header
// and body, so the crc covers both (it is "the bytes after the header").
constexpr size_t kNamedHeaderSize = 16;

void put_u16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

uint16_t get_u16(const uint8_t* data) {
    return static_cast<uint16_t>(data[0] | (data[1] << 8));
}

uint32_t get_u32_at(const uint8_t* data, size_t pos) {
    return static_cast<uint32_t>(data[pos]) | (static_cast<uint32_t>(data[pos + 1]) << 8) |
           (static_cast<uint32_t>(data[pos + 2]) << 16) |
           (static_cast<uint32_t>(data[pos + 3]) << 24);
}

// The dictionary one named file carries: each distinct saved id once, with the
// name its registry gave it, in id order so the bytes are stable.
std::vector<std::pair<uint16_t, std::string>> save_dictionary(
    const EditMap& edit_map, const BlockRegistry& blocks, const ItemRegistry& items) {
    std::map<uint16_t, std::string> names;
    for (const auto& entry : edit_map.edits) {
        const uint16_t id = static_cast<uint16_t>(entry.second);
        if (names.find(id) == names.end()) {
            names.emplace(id, save_name_for_id(id, blocks, items));
        }
    }
    return std::vector<std::pair<uint16_t, std::string>>(names.begin(), names.end());
}

void write_body(std::vector<uint8_t>& out, const EditMap& edit_map) {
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

        // Block ID (legacy positional id, or the dictionary key in the named layout)
        put_u16(out, block_id);
    }
}

// The named layout's decode tail, shared by the primary and backup reads: the
// dictionary resolves each saved id to a live one BEFORE the body is read, so a
// reordered data file cannot move an edit onto a different block.
bool deserialize_named(const uint8_t* data, size_t size, EditMap& out_edit_map,
                       const BlockRegistry& registry, const ItemRegistry& items) {
    if (size < kNamedHeaderSize) return false;

    const uint32_t count = get_u32_at(data, 4);
    const uint32_t dict_count = get_u32_at(data, 8);
    const uint32_t expected_crc = get_u32_at(data, 12);

    size_t pos = kNamedHeaderSize;

    // Dictionary: [old_id:u16][name_len:u16][name] x dict_count. Names longer than
    // the field can hold are a corrupt file, not a long name. Every entry costs
    // at least its 4-byte header, so a count the remaining bytes cannot hold is
    // rejected here -- before `reserve` turns it into a multi-GB allocation.
    if (dict_count > (size - kNamedHeaderSize) / 4) return false;
    std::unordered_map<uint16_t, BlockID> translate;
    translate.reserve(dict_count);
    const BlockID placeholder = save_placeholder_id(registry);
    std::vector<std::string> unresolved;
    for (uint32_t i = 0; i < dict_count; ++i) {
        if (pos + 4 > size) return false;
        const uint16_t old_id = get_u16(data + pos);
        const uint16_t name_len = get_u16(data + pos + 2);
        pos += 4;
        if (pos + name_len > size) return false;
        const std::string name(reinterpret_cast<const char*>(data + pos), name_len);
        pos += name_len;

        bool resolved = false;
        BlockID live = resolve_save_name(name, registry, items, &resolved);
        if (!resolved) {
            // Removed content lands on the placeholder, loudly: the name is what
            // the save asked for and nothing here answers it.
            unresolved.push_back(name);
            live = placeholder;
        }
        translate[old_id] = live;
    }
    if (!unresolved.empty()) {
        std::fprintf(stderr,
                     "WARNING: edit map: %zu saved name(s) unknown to this build; "
                     "using missing_block (first: \"%s\")\n",
                     unresolved.size(), unresolved.front().c_str());
    }

    const size_t expected_body_size =
        static_cast<size_t>(count) * (EDIT_COORD_FIELD_BYTES + 2);
    if (size != pos + expected_body_size) return false;

    const uint32_t actual_crc = crc32(data + kNamedHeaderSize, size - kNamedHeaderSize);
    if (actual_crc != expected_crc) return false;

    for (uint32_t i = 0; i < count; i++) {
        if (pos + EDIT_COORD_FIELD_BYTES + 2 > size) return false;

        uint32_t packed_coord = 0;
        for (int32_t byte = 0; byte < EDIT_COORD_FIELD_BYTES; ++byte) {
            packed_coord |= static_cast<uint32_t>(data[pos]) << (8 * byte);
            ++pos;
        }

        const uint16_t saved_id = get_u16(data + pos);
        pos += 2;

        if (packed_coord >> (3 * EDIT_COORD_BITS)) return false;

        // Every id the serializer writes is in the dictionary; one that is not
        // is a file this build did not write, and guessing its block is how a
        // save corrupts quietly. The placeholder is for names, not for holes.
        const auto it = translate.find(saved_id);
        if (it == translate.end()) return false;

        out_edit_map.edits[packed_coord] = it->second;
    }
    return true;
}

} // namespace

void serialize_edit_map(const EditMap& edit_map, std::vector<uint8_t>& out,
                        const BlockRegistry& blocks, const ItemRegistry& items) {
    out.clear();

    const auto dictionary = save_dictionary(edit_map, blocks, items);
    const size_t entry_size = static_cast<size_t>(EDIT_COORD_FIELD_BYTES) + 2;
    size_t dict_size = 0;
    for (const auto& entry : dictionary) {
        dict_size += 4 + entry.second.size();
    }
    const size_t body_size = edit_map.size() * entry_size;

    // Header (16 bytes: version, count, dict count, crc) + dictionary + body.
    out.reserve(kNamedHeaderSize + dict_size + body_size);
    out.resize(kNamedHeaderSize);

    // Dictionary first: the body's ids are its keys.
    for (const auto& entry : dictionary) {
        put_u16(out, entry.first);
        put_u16(out, static_cast<uint16_t>(entry.second.size()));
        out.insert(out.end(), entry.second.begin(), entry.second.end());
    }
    write_body(out, edit_map);

    // CRC32 over the dictionary and the body -- everything after the header.
    const uint32_t crc = crc32(out.data() + kNamedHeaderSize, out.size() - kNamedHeaderSize);

    size_t pos = 0;
    const auto put32 = [&out](size_t at, uint32_t v) {
        out[at] = static_cast<uint8_t>(v & 0xFF);
        out[at + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        out[at + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        out[at + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    };
    put32(pos, EDIT_MAP_VERSION); pos += 4;
    put32(pos, static_cast<uint32_t>(edit_map.size())); pos += 4;
    put32(pos, static_cast<uint32_t>(dictionary.size())); pos += 4;
    put32(pos, crc); pos += 4;
}

bool deserialize_edit_map(const uint8_t* data, size_t size, EditMap& out_edit_map,
                          const BlockRegistry& registry, const ItemRegistry& items) {
    out_edit_map.clear();

    if (data == nullptr || size < 12) return false;

    const uint32_t version = get_u32_at(data, 0);
    if (version == EDIT_MAP_VERSION) {
        return deserialize_named(data, size, out_edit_map, registry, items);
    }
    if (version != EDIT_MAP_VERSION_LEGACY) return false;

    // Legacy positional layout: [version][count][crc32] + body, exactly as v1/v2
    // always read. The ids are this build's positional ids already, so the only
    // check is the range one that has always been here.
    const uint32_t count = get_u32_at(data, 4);
    const uint32_t expected_crc = get_u32_at(data, 8);

    const size_t expected_body_size =
        static_cast<size_t>(count) * (EDIT_COORD_FIELD_BYTES + 2);
    if (size != 12 + expected_body_size) return false;

    const uint32_t actual_crc = crc32(data + 12, expected_body_size);
    if (actual_crc != expected_crc) return false;

    const size_t registered_count = registry.get_count();

    size_t pos = 12;
    const size_t entry_size = static_cast<size_t>(EDIT_COORD_FIELD_BYTES) + 2;
    for (uint32_t i = 0; i < count; i++) {
        if (pos + entry_size > size) return false;

        uint32_t packed_coord = 0;
        for (int32_t byte = 0; byte < EDIT_COORD_FIELD_BYTES; ++byte) {
            packed_coord |= static_cast<uint32_t>(data[pos]) << (8 * byte);
            ++pos;
        }

        const uint16_t block_id = get_u16(data + pos);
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
                           const EditMap& edit_map, bool keep_backup,
                           const BlockRegistry& blocks, const ItemRegistry& items) {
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
    serialize_edit_map(edit_map, data, blocks, items);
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
                             EditMap& out_edit_map, const BlockRegistry& registry,
                             const ItemRegistry& items) {
    const std::string filename(path);
    const std::string backup_filename = filename + ".bak";
    std::vector<uint8_t> primary;
    std::vector<uint8_t> backup;
    (void)platform.read_bytes(filename, primary);
    (void)platform.read_bytes(backup_filename, backup);
    if (primary.empty() && backup.empty()) return false;

    EditMapRecovery recovery = recover_edit_map(primary, backup, out_edit_map, registry, items);
    if (recovery.recovered && recovery.used_backup) {
        // Self-heal the primary from the recovered backup WITHOUT rotating the
        // backup: the good .bak stays until the new primary is in place, so a
        // failed or interrupted write still leaves the backup to load next time.
        (void)save_edit_map_to_file(platform, filename, out_edit_map, false, registry, items);
    }
    return recovery.recovered;
}

EditMapRecovery recover_edit_map(const std::vector<uint8_t>& primary,
                                 const std::vector<uint8_t>& backup,
                                 EditMap& out_edit_map,
                                 const BlockRegistry& registry,
                                 const ItemRegistry& items) {
    if (!primary.empty() && deserialize_edit_map(primary.data(), primary.size(), out_edit_map, registry, items)) {
        return EditMapRecovery{true, false};
    }
    if (!backup.empty() && deserialize_edit_map(backup.data(), backup.size(), out_edit_map, registry, items)) {
        return EditMapRecovery{true, true};
    }
    out_edit_map.clear();
    return EditMapRecovery{false, false};
}

} // namespace VoxelEngine
