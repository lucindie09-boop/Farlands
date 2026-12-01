#include "schematic/nbt_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

using namespace VoxelEngine::schematic;

// NBT is the container every block file is built on, and a pasted schematic is
// the one place bytes from someone else's tool reach this code. The reader is a
// forward cursor rather than a tree, so the harness walks it the way the parsers
// do -- root, then one entry at a time, reading what it wants and skipping the
// rest -- in both byte orders, because a writer's endianness is not in the file.
namespace {

// Deep enough for anything a block file holds, shallow enough that a corrupt
// length cannot recurse the harness itself out of stack.
constexpr int kMaxWalkDepth = 64;

bool walk_entries(NbtReader& reader, int depth);
bool consume_compound(NbtReader& reader, int depth);

// Reads exactly the payload the entry names, so the cursor stays consistent and
// the next entry can be read. False means the payload was malformed, which for
// hostile input is an answer, not a failure of the harness.
bool consume(NbtReader& reader, NbtTag type, int depth) {
    if (depth > kMaxWalkDepth) return reader.skip_value();
    switch (type) {
        case NbtTag::Byte: {
            int8_t value = 0;
            return reader.read_i8(value);
        }
        case NbtTag::Short: {
            int16_t value = 0;
            return reader.read_i16(value);
        }
        case NbtTag::Int: {
            int32_t value = 0;
            if ((depth % 2) == 0) return reader.read_i32(value);
            int64_t widened = 0;
            return reader.read_any_int(widened);
        }
        case NbtTag::Long: {
            int64_t value = 0;
            return reader.read_i64(value);
        }
        case NbtTag::String: {
            std::string value;
            return reader.read_string(value);
        }
        case NbtTag::ByteArray: {
            const uint8_t* payload = nullptr;
            size_t length = 0;
            return reader.read_byte_array(payload, length);
        }
        case NbtTag::IntArray: {
            std::vector<int32_t> values;
            return reader.read_int_array(values);
        }
        case NbtTag::Compound:
            return consume_compound(reader, depth);
        case NbtTag::List: {
            NbtTag element = NbtTag::End;
            int32_t count = 0;
            if (!reader.read_list_header(element, count)) return false;
            for (int32_t i = 0; i < count; ++i) {
                if (!consume(reader, element, depth + 1)) return false;
            }
            return true;
        }
        // Float, double and long-array payloads have no accessor; skipping is the
        // path the parsers take for fields they do not want.
        case NbtTag::Float:
        case NbtTag::Double:
        case NbtTag::LongArray:
            return reader.skip_value();
        case NbtTag::End:
            return false;  // next_entry never hands out an End tag
    }
    return reader.skip_value();
}

// The entries of the compound the cursor already sits in: the root right after
// read_root, and any compound a push_compound has entered.
bool walk_entries(NbtReader& reader, int depth) {
    NbtReader::Entry entry;
    while (reader.next_entry(entry)) {
        if (!consume(reader, entry.type, depth + 1)) return false;
    }
    return reader.ok();
}

bool consume_compound(NbtReader& reader, int depth) {
    if (!reader.push_compound()) return false;
    if (!walk_entries(reader, depth)) return false;
    return reader.pop_compound();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    for (NbtByteOrder order : {NbtByteOrder::BigEndian, NbtByteOrder::LittleEndian}) {
        NbtReader reader(data, size, order);
        std::string root_name;
        if (!reader.read_root(root_name)) continue;

        // The cursor must never claim more bytes than the buffer holds, whatever
        // the declared lengths say.
        if (reader.bytes_left() > size) std::abort();

        // read_root leaves the cursor inside the root compound, so its entries
        // are walked directly rather than entered again.
        walk_entries(reader, 0);
        if (!reader.ok() && reader.error().empty()) std::abort();
        if (reader.bytes_left() > size) std::abort();
    }

    return 0;
}
