#include "doctest.h"

// The digest `tools/save_dump.cpp` prints is the thing two writers of one save are
// compared by, so its text is pinned here on hand-built bytes: a change in the encoding,
// in the sort order or in the crc's scope is a failing test rather than a quietly
// different answer on the next run.
//
// The expected values were taken from `save_dump` itself once, over bytes built by
// tools/make_save_fixture.py: the numbers below are that run's, written down.

#include "tools/save_dump_format.hpp"

#include <string>
#include <vector>

namespace {

void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFu));
    }
}

void put_f32(std::vector<uint8_t>& out, float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u32(out, bits);
}

// world.meta version 3 as save_world_metadata writes it: 48 bytes.
std::vector<uint8_t> meta_bytes(float sea_level) {
    std::vector<uint8_t> out;
    put_u32(out, 0x574F524Cu);
    put_u32(out, 3);
    put_u32(out, 12345u);
    put_f32(out, sea_level);
    put_u32(out, 0);
    put_f32(out, 0.5f);
    put_f32(out, 1.0f);
    put_u32(out, 3);
    put_f32(out, 1.0f);
    put_f32(out, 1.0f);
    put_f32(out, 1.0f);
    put_u32(out, 3);
    return out;
}

// One edit file: [version][count][crc of the body][(coord u16, block u16) x count].
// `order` is the sequence of entries in the BODY, so a test can write the same edits in
// a different order and require the same digest.
struct Edit {
    uint16_t coord = 0;
    uint16_t block = 0;
};

std::vector<uint8_t> edit_bytes(const std::vector<Edit>& body_entries) {
    std::vector<uint8_t> body;
    for (const Edit& entry : body_entries) {
        body.push_back(static_cast<uint8_t>(entry.coord & 0xFFu));
        body.push_back(static_cast<uint8_t>(entry.coord >> 8));
        body.push_back(static_cast<uint8_t>(entry.block & 0xFFu));
        body.push_back(static_cast<uint8_t>(entry.block >> 8));
    }
    std::vector<uint8_t> out;
    put_u32(out, 1);
    put_u32(out, static_cast<uint32_t>(body_entries.size()));
    put_u32(out, save_dump::crc32(body.data(), body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

uint16_t pack(int32_t x, int32_t y, int32_t z) {
    constexpr uint32_t kMask = 31u;
    return static_cast<uint16_t>((static_cast<uint32_t>(x) & kMask) |
                                 ((static_cast<uint32_t>(y) & kMask) << 5) |
                                 ((static_cast<uint32_t>(z) & kMask) << 10));
}

std::vector<uint8_t> inventory_bytes() {
    std::vector<uint8_t> out;
    put_u32(out, 0x494E5645u);
    put_u32(out, 2);
    for (int i = 0; i < 9 + 27; ++i) {
        put_u32(out, i == 0 ? 1u : 0u);   // stone in hotbar slot 0
        put_u32(out, i == 0 ? 64u : 0u);
    }
    put_u32(out, 2);
    put_u32(out, save_dump::crc32(out.data(), out.size()));
    return out;
}

} // namespace

TEST_CASE("save_dump: world.meta prints its fields and its size") {
    const std::string line = save_dump::format_meta(meta_bytes(200.0f));
    CHECK(line == "meta magic=WORL meta_version=3 seed=12345 sea_level=200 bedrock=0"
                  " cave_threshold=0.5 cave_scale=1 subsurface=3 temp=1 humidity=1"
                  " biome_size=1 chunk_format=3 bytes=48");
}

TEST_CASE("save_dump: a meta version this reader does not know is named, not decoded") {
    std::vector<uint8_t> bytes = meta_bytes(200.0f);
    bytes[4] = 9;  // meta version 9
    const std::string line = save_dump::format_meta(bytes);
    CHECK(line == "meta error=unknown_version meta_version=9 bytes=48");
    CHECK(save_dump::format_meta(std::vector<uint8_t>{'W'}) == "meta error=shorter_than_8 bytes=1");
}

TEST_CASE("save_dump: the chunk digest is over the decoded cells, sorted") {
    // The fixture's own chunk (0, 0, 0): three cells, and the values `save_dump` printed
    // for them. The canonical crc is over the sorted cells; the file crc is over the body
    // as it was written.
    const std::vector<Edit> ordered = {{pack(10, 20, 12), 1}, {pack(11, 20, 12), 0},
                                       {pack(12, 20, 12), 1}};
    const std::string line = save_dump::format_edit_file(0, 0, 0, edit_bytes(ordered));
    CHECK(line == "chunk 0 0 0 edits=3 version=1 crc=0x2C80BD9D file_crc=0xC637FCC6"
                  " crc_ok=yes bytes=24\n"
                  "edit 10 20 12 1\n"
                  "edit 11 20 12 0\n"
                  "edit 12 20 12 1\n");
}

namespace {

// A chunk line without its `file_crc=`, which follows the body's byte order and so is
// the one field two writers of the same cells are allowed to differ in.
std::string without_file_crc(const std::string& line) {
    const std::string key = " file_crc=";
    const size_t at = line.find(key);
    if (at == std::string::npos) return line;
    const size_t end = line.find(' ', at + key.size());
    return line.substr(0, at) + (end == std::string::npos ? std::string() : line.substr(end));
}

} // namespace

TEST_CASE("save_dump: the same cells in another order print the same digest") {
    const std::vector<Edit> ordered = {{pack(10, 20, 12), 1}, {pack(11, 20, 12), 0},
                                       {pack(12, 20, 12), 1}};
    const std::vector<Edit> shuffled = {{pack(12, 20, 12), 1}, {pack(10, 20, 12), 1},
                                        {pack(11, 20, 12), 0}};
    const std::string first = save_dump::format_edit_file(0, 0, 0, edit_bytes(ordered));
    const std::string second = save_dump::format_edit_file(0, 0, 0, edit_bytes(shuffled));
    // The cells and their canonical crc agree; only the body's own crc moves.
    CHECK(without_file_crc(first) == without_file_crc(second));
    CHECK(first.find("crc=0x2C80BD9D") == second.find("crc=0x2C80BD9D"));
    // The file's own crc follows the body, so it is the one thing that differs.
    const save_dump::EditFile a = save_dump::parse_edit_file(edit_bytes(ordered));
    const save_dump::EditFile b = save_dump::parse_edit_file(edit_bytes(shuffled));
    CHECK(a.stored_crc != b.stored_crc);
    CHECK(a.body_crc == a.stored_crc);
    CHECK(b.body_crc == b.stored_crc);
}

TEST_CASE("save_dump: a corrupt edit body is reported, not hidden") {
    std::vector<uint8_t> bytes = edit_bytes({{pack(1, 2, 3), 1}});
    bytes.back() = 0x7F;  // flip a byte of the block id
    const save_dump::EditFile file = save_dump::parse_edit_file(bytes);
    CHECK(file.parsed);
    CHECK_FALSE(file.crc_ok);
    CHECK(file.body_crc != file.stored_crc);
    CHECK(save_dump::format_edit_file(0, 0, 0, bytes).find("crc_ok=no") != std::string::npos);
}

TEST_CASE("save_dump: an edit-map version decides the coordinate width and layout") {
    // Versions 1/2 are the legacy positional layouts, 3/4 the named ones at the
    // same widths. A file that says 4 must not be read with version 1's field
    // size, which is what the game refuses too.
    CHECK(save_dump::edit_layout(1).field_bytes == 2);
    CHECK_FALSE(save_dump::edit_layout(1).named);
    CHECK(save_dump::edit_layout(2).field_bytes == 4);
    CHECK_FALSE(save_dump::edit_layout(2).named);
    CHECK(save_dump::edit_layout(3).field_bytes == 2);
    CHECK(save_dump::edit_layout(3).named);
    CHECK(save_dump::edit_layout(4).field_bytes == 4);
    CHECK(save_dump::edit_layout(4).named);
    CHECK(save_dump::edit_layout(5).field_bytes == 0);
    const save_dump::EditFile bad = save_dump::parse_edit_file(std::vector<uint8_t>{5, 0, 0, 0, 0, 0, 0, 0,
                                                                                   0, 0, 0, 0});
    CHECK_FALSE(bad.parsed);
    CHECK(bad.why == "unknown edit-map version");
}

namespace {

// A named (v3) edit file as serialize_edit_map writes it: a 16-byte header
// [version][count][dict_count][crc32], the dictionary [old_id u16][name_len u16]
// [name] x dict_count, then the body [(coord u16, old_id u16) x count]. The crc32
// covers the dictionary and the body.
std::vector<uint8_t> named_edit_bytes(
        const std::vector<std::pair<uint16_t, std::string>>& dict,
        const std::vector<Edit>& body_entries) {
    std::vector<uint8_t> tail;
    for (const auto& entry : dict) {
        tail.push_back(static_cast<uint8_t>(entry.first & 0xFFu));
        tail.push_back(static_cast<uint8_t>(entry.first >> 8));
        tail.push_back(static_cast<uint8_t>(entry.second.size() & 0xFFu));
        tail.push_back(static_cast<uint8_t>(entry.second.size() >> 8));
        tail.insert(tail.end(), entry.second.begin(), entry.second.end());
    }
    for (const Edit& entry : body_entries) {
        tail.push_back(static_cast<uint8_t>(entry.coord & 0xFFu));
        tail.push_back(static_cast<uint8_t>(entry.coord >> 8));
        tail.push_back(static_cast<uint8_t>(entry.block & 0xFFu));
        tail.push_back(static_cast<uint8_t>(entry.block >> 8));
    }
    std::vector<uint8_t> out;
    put_u32(out, 3);
    put_u32(out, static_cast<uint32_t>(body_entries.size()));
    put_u32(out, static_cast<uint32_t>(dict.size()));
    put_u32(out, save_dump::crc32(tail.data(), tail.size()));
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

} // namespace

TEST_CASE("save_dump: a named edit file prints names and crcs them, not keys") {
    const std::vector<std::pair<uint16_t, std::string>> dict = {{7, "stone"}, {9, "torch"}};
    const std::vector<Edit> body = {{pack(10, 20, 12), 7}, {pack(11, 20, 12), 9}};
    const std::string line = save_dump::format_edit_file(0, 0, 0, named_edit_bytes(dict, body));
    CHECK(line == "chunk 0 0 0 edits=2 version=3 crc=0x2736A165 file_crc=0xFDD5BDAA"
                  " crc_ok=yes bytes=42\n"
                  "edit 10 20 12 stone\n"
                  "edit 11 20 12 torch\n");
}

TEST_CASE("save_dump: the same names under different keys print the same digest") {
    // The dictionary exists so a reordered data file cannot move an edit: two
    // saves whose ids differ but whose names match must digest identically.
    const std::vector<Edit> first_body = {{pack(10, 20, 12), 7}, {pack(11, 20, 12), 9}};
    const std::vector<Edit> second_body = {{pack(10, 20, 12), 4}, {pack(11, 20, 12), 2}};
    const std::string first = save_dump::format_edit_file(
        0, 0, 0, named_edit_bytes({{7, "stone"}, {9, "torch"}}, first_body));
    const std::string second = save_dump::format_edit_file(
        0, 0, 0, named_edit_bytes({{4, "stone"}, {2, "torch"}}, second_body));
    CHECK(without_file_crc(first) == without_file_crc(second));
}

TEST_CASE("save_dump: the inventory prints its slots and refuses an unknown version") {
    const std::vector<uint8_t> bytes = inventory_bytes();
    const std::string line = save_dump::format_inventory(bytes);
    CHECK(line.rfind("inventory magic=INVE version=2 selected=2 crc=0x", 0) == 0);
    CHECK(line.find(" crc_ok=yes bytes=304") != std::string::npos);
    CHECK(save_dump::format_inventory_slots(bytes) == "slot hotbar 0 id=1 count=64\n");

    std::vector<uint8_t> future = bytes;
    future[4] = 7;  // version 7
    CHECK(save_dump::format_inventory(future) == "inventory error=unknown_version version=7"
                                                " bytes=304");
    CHECK(save_dump::format_inventory(std::vector<uint8_t>{}).empty() == false);
}

TEST_CASE("save_dump: a named inventory prints slot names, not dictionary keys") {
    // INVE v3: [magic][version][dict_count][old_id u32][name_len u16][name] x n,
    // then the v2 slot body, selection and crc32 trailer.
    std::vector<uint8_t> out;
    put_u32(out, 0x494E5645u);
    put_u32(out, 3);
    put_u32(out, 1);                    // one dictionary entry
    put_u32(out, 5);                    // old_id
    out.push_back(5);
    out.push_back(0);                   // name_len u16
    const char name[] = "stone";
    out.insert(out.end(), name, name + 5);
    for (int i = 0; i < 9 + 27; ++i) {
        put_u32(out, i == 0 ? 5u : 0u);
        put_u32(out, i == 0 ? 64u : 0u);
    }
    put_u32(out, 1);                    // selected slot
    put_u32(out, save_dump::crc32(out.data(), out.size()));

    const std::string line = save_dump::format_inventory(out);
    CHECK(line.rfind("inventory magic=INVE version=3 selected=1 crc=0x", 0) == 0);
    CHECK(line.find(" crc_ok=yes bytes=319") != std::string::npos);
    CHECK(save_dump::format_inventory_slots(out) == "slot hotbar 0 name=stone count=64\n");
}

TEST_CASE("save_dump: chunk file names parse by the game's own rule") {
    const save_dump::ChunkName plain = save_dump::parse_chunk_name("chunk_3_-1_0.edit");
    CHECK(plain.matches);
    CHECK(plain.x == 3);
    CHECK(plain.y == -1);
    CHECK(plain.z == 0);
    CHECK_FALSE(plain.backup);

    const save_dump::ChunkName backup = save_dump::parse_chunk_name("chunk_3_-1_0.edit.bak");
    CHECK(backup.matches);
    CHECK(backup.backup);
    CHECK(backup.y == -1);

    CHECK_FALSE(save_dump::parse_chunk_name("world.meta").matches);
    CHECK_FALSE(save_dump::parse_chunk_name("chunk_1_2.edit").matches);
    CHECK_FALSE(save_dump::parse_chunk_name("inventory.bin").matches);
    // A name whose numbers do not parse is chunk 0, which is the game's rule too.
    const save_dump::ChunkName odd = save_dump::parse_chunk_name("chunk_a_b_c.edit");
    CHECK(odd.matches);
    CHECK(odd.x == 0);
    CHECK(odd.z == 0);
}
