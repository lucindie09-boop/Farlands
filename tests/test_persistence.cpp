#include "doctest.h"
#include "core/edit_map.hpp"
#include "core/chunk_coords.hpp"
#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/crc32.hpp"
#include "core/save_names.hpp"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <vector>
#include <memory>
#include <algorithm>

using namespace VoxelEngine;

TEST_CASE("edit map round-trip preserves all block data") {
    BlockRegistry::get_instance().initialize_default_blocks();
    EditMap original;
    
    original.set_block(0, 0, 0, BlockIDs::STONE);
    original.set_block(31, 31, 31, BlockIDs::GRASS);
    original.set_block(16, 16, 16, BlockIDs::LIGHT_BLOCK);
    original.set_block(5, 20, 10, BlockIDs::SAND);
    original.set_block(25, 1, 29, BlockIDs::WOOD);
    
    std::vector<uint8_t> data;
    serialize_edit_map(original, data);

    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(ok);
    
    CHECK(loaded.get_block(0, 0, 0, BlockIDs::AIR) == BlockIDs::STONE);
    CHECK(loaded.get_block(31, 31, 31, BlockIDs::AIR) == BlockIDs::GRASS);
    CHECK(loaded.get_block(16, 16, 16, BlockIDs::AIR) == BlockIDs::LIGHT_BLOCK);
    CHECK(loaded.get_block(5, 20, 10, BlockIDs::AIR) == BlockIDs::SAND);
    CHECK(loaded.get_block(25, 1, 29, BlockIDs::AIR) == BlockIDs::WOOD);
}

TEST_CASE("edit map last-write-wins coalescing") {
    BlockRegistry::get_instance().initialize_default_blocks();
    EditMap edit_map;
    
    // Place a block
    edit_map.set_block(10, 10, 10, BlockIDs::STONE);
    CHECK(edit_map.size() == 1);
    
    // Overwrite the same coordinate
    edit_map.set_block(10, 10, 10, BlockIDs::GRASS);
    CHECK(edit_map.size() == 1); // Still one entry
    CHECK(edit_map.get_block(10, 10, 10, BlockIDs::AIR) == BlockIDs::GRASS);
}

TEST_CASE("edit map coordinate packing/unpacking") {
    for (int32_t x = 0; x < 32; x++) {
        for (int32_t y = 0; y < 32; y++) {
            for (int32_t z = 0; z < 32; z++) {
                uint32_t packed = EditMap::pack_coord(x, y, z);
                int32_t rx, ry, rz;
                EditMap::unpack_coord(packed, rx, ry, rz);
                CHECK(rx == x);
                CHECK(ry == y);
                CHECK(rz == z);
            }
        }
    }
}

TEST_CASE("empty edit map serializes to empty") {
    EditMap empty;
    std::vector<uint8_t> data;
    serialize_edit_map(empty, data);
    
    // Header only: version (4) + count (4) + dict count (4) + crc (4) = 16 bytes
    CHECK(data.size() == 16);
    
    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(ok);
    CHECK(loaded.empty());
}

TEST_CASE("edit map CRC32 mismatch detection") {
    BlockRegistry::get_instance().initialize_default_blocks();
    EditMap original;
    original.set_block(10, 10, 10, BlockIDs::STONE);
    
    std::vector<uint8_t> data;
    serialize_edit_map(original, data);
    
    // Corrupt the CRC32 (the named layout's crc is the header's last word)
    data[15] ^= 0xFF;

    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(!ok);
}

TEST_CASE("edit map body corruption detection") {
    BlockRegistry::get_instance().initialize_default_blocks();
    EditMap original;
    original.set_block(10, 10, 10, BlockIDs::STONE);
    
    std::vector<uint8_t> data;
    serialize_edit_map(original, data);
    
    // Corrupt a byte in the body: 16-byte header, then the dictionary (one
    // "stone" entry: 4 + 5 bytes), then the first edit's coordinate.
    data[16 + 4 + 5] ^= 0xFF;

    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(!ok);
}

TEST_CASE("edit map removes blocks") {
    BlockRegistry::get_instance().initialize_default_blocks();
    EditMap edit_map;
    
    edit_map.set_block(10, 10, 10, BlockIDs::STONE);
    CHECK(edit_map.has_edit(10, 10, 10));
    
    edit_map.remove_block(10, 10, 10);
    CHECK(!edit_map.has_edit(10, 10, 10));
    CHECK(edit_map.size() == 0);
}

TEST_CASE("edit map serialization size scales with edit count") {
    BlockRegistry::get_instance().initialize_default_blocks();
    
    // Test with unique coordinates only
    for (int num_edits = 0; num_edits <= 100; num_edits += 10) {
        EditMap edit_map;
        for (int i = 0; i < num_edits; i++) {
            // Use unique coordinates by making i a linear index
            int x = i % 32;
            int y = (i / 32) % 32;
            int z = (i / 1024) % 32;
            if (z < 32) { // Only add if z is in valid range
                edit_map.set_block(x, y, z, static_cast<BlockID>(i % 10));
            }
        }
        
        std::vector<uint8_t> data;
        serialize_edit_map(edit_map, data);

        // Expected size: 16-byte header + the dictionary (4 + name bytes per
        // distinct id) + 4 bytes per edit
        size_t dict_bytes = 0;
        {
            std::map<uint16_t, bool> distinct;
            for (const auto& entry : edit_map.edits) distinct[entry.second] = true;
            for (const auto& entry : distinct) {
                dict_bytes += 4 + save_name_for_id(entry.first,
                                                 BlockRegistry::get_instance(),
                                                 ItemRegistry::get_instance()).size();
            }
        }
        size_t expected_size = 16 + dict_bytes + (edit_map.size() * 4);
        CHECK(data.size() == expected_size);
    }
}

TEST_CASE("edit map rejects invalid block IDs") {
    BlockRegistry::get_instance().initialize_default_blocks();
    
    // Manually construct a malformed edit map with an invalid block ID
    std::vector<uint8_t> data;
    data.resize(16); // 12-byte header + 1 edit (4 bytes)
    
    // Write header
    data[0] = 1; data[1] = 0; data[2] = 0; data[3] = 0; // version = 1
    data[4] = 1; data[5] = 0; data[6] = 0; data[7] = 0; // count = 1
    data[8] = 0; data[9] = 0; data[10] = 0; data[11] = 0; // CRC placeholder
    
    // Write malformed edit: valid coord, invalid block ID (300, MAX_BLOCK_TYPES is 256)
    // Stored as little-endian: low byte first, high byte second
    data[12] = 0; data[13] = 0; // coord = 0
    data[14] = 44; data[15] = 1; // block_id = 300 (0x012C)

    // Recompute CRC
    uint32_t crc = crc32(data.data() + 12, 4);
    data[8] = crc & 0xFF;
    data[9] = (crc >> 8) & 0xFF;
    data[10] = (crc >> 16) & 0xFF;
    data[11] = (crc >> 24) & 0xFF;

    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(!ok);
}

TEST_CASE("edit map rejects malformed coordinate packing") {
    BlockRegistry::get_instance().initialize_default_blocks();
    
    // Manually construct a malformed edit map with bit 15 set in coordinate
    std::vector<uint8_t> data;
    data.resize(16); // 12-byte header + 1 edit (4 bytes)
    
    // Write header
    data[0] = 1; data[1] = 0; data[2] = 0; data[3] = 0; // version = 1
    data[4] = 1; data[5] = 0; data[6] = 0; data[7] = 0; // count = 1
    data[8] = 0; data[9] = 0; data[10] = 0; data[11] = 0; // CRC placeholder
    
    // Write malformed edit: bit 15 set in coord (invalid)
    // Stored as little-endian: low byte first, high byte second
    data[12] = 0x00; data[13] = 0x80; // coord = 0x8000 (bit 15 set)
    data[14] = 1; data[15] = 0; // block_id = 1 (valid)

    // Recompute CRC
    uint32_t crc = crc32(data.data() + 12, 4);
    data[8] = crc & 0xFF;
    data[9] = (crc >> 8) & 0xFF;
    data[10] = (crc >> 16) & 0xFF;
    data[11] = (crc >> 24) & 0xFF;

    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(!ok);
}

TEST_CASE("edit map rejects version mismatch") {
    BlockRegistry::get_instance().initialize_default_blocks();
    
    // Construct an edit map with wrong version
    std::vector<uint8_t> data;
    data.resize(12);
    
    // Write header with version = 99
    data[0] = 99; data[1] = 0; data[2] = 0; data[3] = 0; // version = 99
    data[4] = 0; data[5] = 0; data[6] = 0; data[7] = 0; // count = 0
    data[8] = 0; data[9] = 0; data[10] = 0; data[11] = 0; // CRC = 0

    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(!ok);
}

TEST_CASE("edit map rejects truncated data") {
    BlockRegistry::get_instance().initialize_default_blocks();
    
    // Truncated header (less than 12 bytes)
    std::vector<uint8_t> data(11, 0);

    EditMap loaded;
    bool ok = deserialize_edit_map(data.data(), data.size(), loaded, BlockRegistry::get_instance());
    CHECK(!ok);
}

TEST_CASE("edit map round-trip integration test") {
    BlockRegistry::get_instance().initialize_default_blocks();
    
    // Simulate player making edits
    EditMap original;
    original.set_block(10, 10, 10, BlockIDs::STONE);
    original.set_block(5, 15, 20, BlockIDs::GRASS);
    original.set_block(31, 0, 31, BlockIDs::DIRT);
    
    // Serialize (save to disk simulation)
    std::vector<uint8_t> saved_data;
    serialize_edit_map(original, saved_data);
    
    // Simulate process restart: clear original map
    EditMap reloaded;
    
    // Deserialize (load from disk simulation)
    bool ok = deserialize_edit_map(saved_data.data(), saved_data.size(), reloaded, BlockRegistry::get_instance());
    CHECK(ok);
    
    // Verify all edits survived the round-trip
    CHECK(reloaded.get_block(10, 10, 10, BlockIDs::AIR) == BlockIDs::STONE);
    CHECK(reloaded.get_block(5, 15, 20, BlockIDs::AIR) == BlockIDs::GRASS);
    CHECK(reloaded.get_block(31, 0, 31, BlockIDs::AIR) == BlockIDs::DIRT);
    
    // Verify coalescing still works after round-trip
    CHECK(reloaded.size() == 3);
}

TEST_CASE("ChunkWorld edit persistence integration test") {
    BlockRegistry::get_instance().initialize_default_blocks();
    
    // Test the critical wiring: edit map load + apply sequence
    // This tests the actual code path that was broken (load function existed but wasn't called)
    
    // Create and populate an edit map
    EditMap original;
    original.set_block(10, 10, 10, BlockIDs::STONE);
    original.set_block(5, 15, 20, BlockIDs::GRASS);
    
    // Serialize to a file (using the same format as ChunkWorld)
    std::vector<uint8_t> saved_data;
    serialize_edit_map(original, saved_data);
    
    // Write to a temporary file (simulating ChunkWorld::write_edit_map_file_locked)
    const char* test_file = "test_integration.edit";
    std::ofstream f(test_file, std::ios::binary);
    f.write(reinterpret_cast<const char*>(saved_data.data()), saved_data.size());
    f.close();
    
    // Clear the original map (simulating process restart where chunk_edit_maps is empty)
    EditMap reloaded;
    
    // Deserialize from file (simulating ChunkWorld::load_edit_map_from_disk)
    std::ifstream in(test_file, std::ios::binary);
    std::vector<uint8_t> loaded_data((std::istreambuf_iterator<char>(in)), 
                                      std::istreambuf_iterator<char>());
    in.close();
    
    bool load_ok = deserialize_edit_map(loaded_data.data(), loaded_data.size(), reloaded, BlockRegistry::get_instance());
    CHECK(load_ok);
    
    // Apply to ChunkData (shared with ChunkWorld::apply_edit_map_to_chunk)
    ChunkData chunk_data;
    chunk_data.clear();
    apply_edit_map_to_chunk(reloaded, chunk_data);
    
    // Verify the edits survived the full round-trip (the critical integration test)
    CHECK(chunk_data.get_block(10, 10, 10) == BlockIDs::STONE);
    CHECK(chunk_data.get_block(5, 15, 20) == BlockIDs::GRASS);
    
    // Clean up
    std::remove(test_file);
}

namespace {

// A named-layout (v3) edit-map file, hand-built: [version][count][dict_count]
// [crc32][dict][body]. `dict_name` is the one name the single entry carries.
std::vector<uint8_t> named_edit_file(const char* dict_name, uint32_t old_id,
                                     uint32_t packed_coord) {
    std::vector<uint8_t> out;
    const auto put16 = [&out](uint16_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    out.resize(16);  // header placeholder, filled once the crc is known
    // Dictionary: [old_id:u16][name_len:u16][name]
    put16(static_cast<uint16_t>(old_id));
    put16(static_cast<uint16_t>(std::strlen(dict_name)));
    out.insert(out.end(), dict_name, dict_name + std::strlen(dict_name));
    // Body: [coord][old_id] at this build's field width (2 bytes at 32)
    for (int b = 0; b < EDIT_COORD_FIELD_BYTES; ++b) {
        out.push_back(static_cast<uint8_t>((packed_coord >> (8 * b)) & 0xFF));
    }
    put16(static_cast<uint16_t>(old_id));
    const uint32_t crc = crc32(out.data() + 16, out.size() - 16);
    const auto put32_at = [&out](size_t at, uint32_t v) {
        for (int s = 0; s < 32; s += 8) {
            out[at + s / 8] = static_cast<uint8_t>((v >> s) & 0xFF);
        }
    };
    put32_at(0, EDIT_MAP_VERSION);
    put32_at(4, 1);  // count
    put32_at(8, 1);  // dict_count
    put32_at(12, crc);
    return out;
}

} // namespace

TEST_CASE("named edit map resolves names, aliases and the placeholder") {
    BlockRegistry& registry = BlockRegistry::get_instance();
    registry.initialize_default_blocks();
    // An alias stands in for a rename: the save spells the old name, the registry
    // answers it with the block's current id.
    registry.add_block_alias("old_stone_name", BlockIDs::STONE);

    const uint32_t coord = EditMap::pack_coord(3, 4, 5);

    // The canonical name resolves to its id.
    {
        std::vector<uint8_t> file = named_edit_file("stone", 1, coord);
        EditMap loaded;
        CHECK(deserialize_edit_map(file.data(), file.size(), loaded, registry));
        CHECK(loaded.edits.at(coord) == BlockIDs::STONE);
    }
    // The alias resolves to the same id -- this is what a rename survives on.
    {
        std::vector<uint8_t> file = named_edit_file("old_stone_name", 1, coord);
        EditMap loaded;
        CHECK(deserialize_edit_map(file.data(), file.size(), loaded, registry));
        CHECK(loaded.edits.at(coord) == BlockIDs::STONE);
    }
    // A name nothing answers lands on the placeholder. The built-in registry has
    // no "missing_block" (that entry lives in block_definitions.json), so the
    // placeholder is AIR here -- the mechanism is what is under test.
    {
        std::vector<uint8_t> file = named_edit_file("no_such_block", 1, coord);
        EditMap loaded;
        CHECK(deserialize_edit_map(file.data(), file.size(), loaded, registry));
        CHECK(loaded.edits.at(coord) == save_placeholder_id(registry));
    }
    // An id the dictionary never names is a corrupt file, not an empty edit.
    {
        std::vector<uint8_t> file = named_edit_file("stone", 1, coord);
        // Point the body's id at 77, which the dictionary does not carry.
        file[file.size() - 2] = 77;
        file[file.size() - 1] = 0;
        const uint32_t crc = crc32(file.data() + 16, file.size() - 16);
        for (int s = 0; s < 32; s += 8) file[12 + s / 8] = static_cast<uint8_t>((crc >> s) & 0xFF);
        EditMap loaded;
        CHECK_FALSE(deserialize_edit_map(file.data(), file.size(), loaded, registry));
    }
}
