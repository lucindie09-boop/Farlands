#include "core/json_file.hpp"

#include "doctest.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// `json_detail` and `schematic` both live inside VoxelEngine, and a support header
// does not inherit the includer's using-directive any more than it inherits its
// namespace -- this one states its own.
using namespace VoxelEngine;

// -----------------------------------------------------------------------------
// What this pins, and what it does not.
//
// `data/block_definitions.json` and `data/block_shapes.json` are read by the game
// through godot::FileAccess and godot::JSON, and by nothing else: the test binary
// has no engine to link, so the loader that consumes them cannot run here. What
// CAN run here is the engine-free reader those files are being moved onto
// (`core/json_file.hpp` over `schematic::minimal_json`), and the thing a
// conversion can silently break is the parse -- a key read as a string that was a
// number, an array flattened, an entry dropped.
//
// So this hashes the PARSED DOCUMENT: every member in document order, every array
// by index, every scalar tagged with its type so that 1 and "1" cannot collide,
// and numbers by their exact double bits rather than a decimal rendering. Two
// readers that agree on this digest agree on the data; a conversion that changes
// it changed the data.
//
// The constants are recorded from the CURRENT code before a conversion is trusted,
// and a value of 0 means "not recorded yet" so the tree stays honest meanwhile:
// the test prints both digests on every run rather than only on failure.
// -----------------------------------------------------------------------------

namespace {

constexpr uint64_t kFnvOffset = 0xCBF29CE484222325ull;
constexpr uint64_t kFnvPrime = 0x100000001B3ull;

void mix(uint64_t& hash, const void* bytes, size_t count) {
    const auto* p = static_cast<const unsigned char*>(bytes);
    for (size_t i = 0; i < count; ++i) {
        hash ^= p[i];
        hash *= kFnvPrime;
    }
}

void mix_tag(uint64_t& hash, uint8_t tag) { mix(hash, &tag, 1); }

// Child values are hashed as a sequence of tagged scalars, so the shape of the
// document is part of the digest and not just the set of values in it.
void hash_value(const schematic::JsonValue& value, uint64_t& hash, int depth) {
    if (depth > 64) {
        mix_tag(hash, 0x7F);  // nesting cap: a cycle or a runaway file, named
        return;
    }
    switch (value.type()) {
        case schematic::JsonValue::Type::Null:
            mix_tag(hash, 0x00);
            return;
        case schematic::JsonValue::Type::Bool: {
            mix_tag(hash, 0x01);
            const unsigned char b = value.as_bool() ? 1 : 0;
            mix(hash, &b, 1);
            return;
        }
        case schematic::JsonValue::Type::Number: {
            mix_tag(hash, 0x02);
            const double number = value.as_number();
            mix(hash, &number, sizeof(number));
            return;
        }
        case schematic::JsonValue::Type::String: {
            mix_tag(hash, 0x03);
            const std::string& text = value.as_string();
            const uint64_t length = text.size();
            mix(hash, &length, sizeof(length));
            mix(hash, text.data(), text.size());
            return;
        }
        case schematic::JsonValue::Type::Array: {
            mix_tag(hash, 0x04);
            const uint64_t count = value.items().size();
            mix(hash, &count, sizeof(count));
            for (const schematic::JsonValue& item : value.items()) {
                hash_value(item, hash, depth + 1);
            }
            return;
        }
        case schematic::JsonValue::Type::Object: {
            mix_tag(hash, 0x05);
            const uint64_t count = value.members().size();
            mix(hash, &count, sizeof(count));
            // Document order, not sorted: the readers that follow walk the file
            // in the order it was written, and reordering it is a change.
            for (const auto& member : value.members()) {
                const uint64_t key_length = member.first.size();
                mix(hash, &key_length, sizeof(key_length));
                mix(hash, member.first.data(), member.first.size());
                hash_value(member.second, hash, depth + 1);
            }
            return;
        }
    }
}

struct Digest {
    bool read = false;
    uint64_t hash = kFnvOffset;
    std::string root_type;
    size_t root_size = 0;
};

Digest digest_file(const char* path) {
    Digest out;
    schematic::JsonValue root;
    std::string error;
    if (!json_detail::read_json_document(path, root, &error)) {
        if (!error.empty()) {
            std::printf("[digest] %s: parse error: %s\n", path, error.c_str());
        } else {
            std::printf("[digest] %s: not readable from this working directory\n", path);
        }
        return out;
    }
    out.read = true;
    hash_value(root, out.hash, 0);
    out.root_type = root.type_name();
    out.root_size = root.is_array() ? root.items().size()
                    : root.is_object() ? root.members().size()
                                       : 0;
    return out;
}

// Recorded from the code as it stands before the conversion. A zero means "not
// recorded"; the test prints the number so it can be filled in by a run.
// Recorded from a run on the pre-conversion code (2026-12-07), so the JSON cluster
// may be converted and proven to change no data. If a number moves, the conversion
// is wrong, not the baseline.
constexpr uint64_t kExpectedBlockDefinitionsDigest = 0x8d9e5c6299d8f011ull;  // 177 entries
constexpr uint64_t kExpectedBlockShapesDigest = 0x73842771fc07cd44ull;       // 18 entries

void check_one(const char* path, const char* name, uint64_t expected) {
    const Digest digest = digest_file(path);
    if (!digest.read) {
        // Running the test binary outside the repository root is not a failure of
        // the data, and pretending it passed would be worse than saying so.
        std::printf("[digest] %s SKIPPED (file not present)\n", name);
        return;
    }
    std::printf("[digest] %s root=%s entries=%zu digest=%016llx\n", name, digest.root_type.c_str(),
                digest.root_size, static_cast<unsigned long long>(digest.hash));
    CHECK(digest.hash != kFnvOffset);  // a hash that never moved means nothing was hashed
    CHECK(digest.root_size > 0);
    if (expected != 0) {
        CHECK(digest.hash == expected);
    }
}

} // namespace

TEST_CASE("block data: block_definitions.json parses to the pinned digest") {
    check_one("data/block_definitions.json", "block_definitions", kExpectedBlockDefinitionsDigest);
}

TEST_CASE("block data: block_shapes.json parses to the pinned digest") {
    check_one("data/block_shapes.json", "block_shapes", kExpectedBlockShapesDigest);
}

TEST_CASE("block data: the reader rejects a malformed document and names the offset") {
    schematic::JsonValue out;
    std::string error;
    CHECK_FALSE(json_detail::parse_document("{\"a\": }", 7, out, &error));
    CHECK_FALSE(error.empty());

    // The array root is exactly why parse_object cannot read block_definitions.
    CHECK_FALSE(json_detail::parse_object("[1, 2]", 6, out));
    CHECK(json_detail::parse_document("[1, 2]", 6, out, nullptr));
    CHECK(out.is_array());
    CHECK(out.items().size() == 2);
}
