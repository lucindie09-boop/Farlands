#ifndef FARLANDS_TOOLS_SAVE_DUMP_FORMAT_HPP
#define FARLANDS_TOOLS_SAVE_DUMP_FORMAT_HPP

// -----------------------------------------------------------------------------
// The digest `tools/save_dump.cpp` prints, and what `tests/test_save_dump_format.cpp`
// pins: a save directory as sorted, stable text.
//
// This is a SECOND reader of the save formats on purpose. A cross-check that calls
// the game's own decoder only proves the decoder agrees with itself; this one reads
// the bytes as documented and re-encodes them, so two files that decode to the same
// edits print the same lines even when their bytes differ (an unordered map writes
// its entries in whatever order it likes).
//
// Formats, as src/world/chunk_world_persistence.cpp and src/core/inventory.cpp write
// them (little-endian everywhere):
//
//   chunks/world.meta   [magic u32 "WORL"][meta version u32]
//                       [seed u32][sea_level f32][bedrock_height u32][reserved f32 x2]
//                       [subsurface u32][temp f32][humidity f32]
//                       [biome_size f32][chunk format u32]
//                       The two reserved floats held the removed cave tuning; they are
//                       still on disk so version 3 files keep their layout. Version 1 has
//                       three extra floats after sea_level and version 2 has seven
//                       dormant ones after the reserved pair; both are skipped the way
//                       the game skips them, so all three print the same fields.
//
//   chunks/chunk_X_Y_Z.edit
//                       [version u32][count u32][crc32 of the body u32]
//                       [(coord u16 or u32, block u16) x count]
//                       Version 1 packs the coordinate in 2 bytes (5 bits a axis),
//                       version 2 in 4 (6 bits); the FILE's version decides, not this
//                       build's. Versions 3 and 4 are the named layouts: a 16-byte
//                       header [version][count][dict_count][crc32], a dictionary of
//                       [old_id u16][name_len u16][name utf8] x dict_count, then the
//                       same body with the dictionary key for the block id. The crc32
//                       covers dictionary AND body, and the digest prints the NAME,
//                       so two saves of one world under different block orderings
//                       compare equal -- the point of the dictionary.
//
//   chunks/inventory.bin
//                       [magic u32 "INVE"][version u32]
//                       [hotbar 9 x (id u32, count u32)][inventory 27 x (id u32, count u32)]
//                       [selected u32]
//                       Version 2 then carries a crc32 of everything before it.
//                       Version 3 puts a dictionary between version and body:
//                       [dict_count u32] then [old_id u32][name_len u16][name] x
//                       dict_count; the slots keep the v2 layout (dictionary key
//                       for id) and the crc32 trailer covers everything before it.
//
// Nothing here opens a file or knows what a directory is: the caller hands over the
// bytes. That is what keeps the header engine-free, and what lets the test pin the
// text on a hand-built input.
// -----------------------------------------------------------------------------

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace save_dump {

// CRC32 (IEEE 802.3), the same table-free form as src/core/crc32.hpp. Written out
// rather than included so the tool links nothing from the engine and so the check
// does not share a bug with the writer.
inline uint32_t crc32(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xFFFFFFFFu;
}

inline uint32_t read_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline float read_f32(const uint8_t* p) {
    const uint32_t bits = read_u32(p);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFu));
    }
}

// printf into a std::string. The digest uses one place for every number so a change
// of format is a change in one line.
inline std::string fmt(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    const int written = std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (written < 0) return std::string();
    return std::string(buffer, static_cast<size_t>(written) < sizeof(buffer)
                                   ? static_cast<size_t>(written)
                                   : sizeof(buffer) - 1);
}

// One edit cell, in the chunk's own local coordinates. `block` is the id the file
// carries: the positional id in a legacy file, the dictionary key in a named one.
// `name` is the dictionary's name for that key (empty in a legacy file, and when a
// named file's dictionary has no entry -- a file the game would refuse, which the
// digest still reports rather than hides).
struct EditEntry {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    uint32_t block = 0;
    std::string name;
    bool named = false;
};

struct EditFile {
    bool parsed = false;      // header and body survived the read
    bool crc_ok = false;      // the body's crc32 matches the one in the header
    uint32_t version = 0;     // the file's version, which decides the coordinate width
    uint32_t count = 0;       // entries the header claims
    uint32_t stored_crc = 0;  // the crc32 the file carries
    uint32_t body_crc = 0;    // the crc32 this reader computes over the body
    std::string why;          // empty, or why the file did not parse
    std::vector<EditEntry> entries;  // sorted by (x, y, z)
};

// The layout a version is: the coordinate field's byte width and whether a name
// dictionary sits between header and body (versions 1/2 legacy, 3/4 named). A
// version this reader does not know is refused, like the game refuses it.
struct EditLayout {
    int32_t field_bytes = 0;
    bool named = false;
};

inline EditLayout edit_layout(uint32_t version) {
    if (version == 1) return {2, false};
    if (version == 2) return {4, false};
    if (version == 3) return {2, true};
    if (version == 4) return {4, true};
    return {0, false};
}

inline EditFile parse_edit_file(const std::vector<uint8_t>& bytes) {
    EditFile out;
    if (bytes.size() < 12) {
        out.why = "shorter than the 12-byte header";
        return out;
    }
    out.version = read_u32(bytes.data());
    out.count = read_u32(bytes.data() + 4);
    const EditLayout layout = edit_layout(out.version);
    if (layout.field_bytes == 0) {
        out.why = "unknown edit-map version";
        return out;
    }
    const size_t header_size = layout.named ? 16 : 12;
    if (bytes.size() < header_size) {
        out.why = layout.named ? "shorter than the 16-byte header"
                               : "shorter than the 12-byte header";
        return out;
    }
    out.stored_crc = read_u32(bytes.data() + (layout.named ? 12 : 8));

    size_t pos = header_size;
    std::vector<std::pair<uint16_t, std::string>> dictionary;
    if (layout.named) {
        const uint32_t dict_count = read_u32(bytes.data() + 8);
        for (uint32_t i = 0; i < dict_count; ++i) {
            if (pos + 4 > bytes.size()) {
                out.why = "dictionary entry runs past the file";
                return out;
            }
            const uint16_t old_id = static_cast<uint16_t>(bytes[pos] |
                                                         (bytes[pos + 1] << 8));
            const uint16_t name_len = static_cast<uint16_t>(bytes[pos + 2] |
                                                           (bytes[pos + 3] << 8));
            pos += 4;
            if (pos + name_len > bytes.size()) {
                out.why = "dictionary name runs past the file";
                return out;
            }
            dictionary.emplace_back(old_id,
                std::string(reinterpret_cast<const char*>(bytes.data() + pos), name_len));
            pos += name_len;
        }
    }

    const size_t entry_size = static_cast<size_t>(layout.field_bytes) + 2u;
    const size_t body_size = static_cast<size_t>(out.count) * entry_size;
    if (bytes.size() - pos != body_size) {
        out.why = "body is not count times the entry size";
        return out;
    }
    out.body_crc = crc32(bytes.data() + header_size, bytes.size() - header_size);
    out.crc_ok = out.body_crc == out.stored_crc;
    const int32_t bits = layout.field_bytes == 2 ? 5 : 6;
    const uint32_t mask = (uint32_t{1} << bits) - 1u;
    out.entries.reserve(out.count);
    for (uint32_t i = 0; i < out.count; ++i) {
        const uint8_t* p = bytes.data() + pos + static_cast<size_t>(i) * entry_size;
        const uint32_t packed = layout.field_bytes == 2
            ? static_cast<uint32_t>(p[0] | (p[1] << 8))
            : read_u32(p);
        EditEntry entry;
        entry.x = static_cast<int32_t>(packed & mask);
        entry.y = static_cast<int32_t>((packed >> bits) & mask);
        entry.z = static_cast<int32_t>((packed >> (2 * bits)) & mask);
        entry.block = static_cast<uint32_t>(p[layout.field_bytes]) |
                      (static_cast<uint32_t>(p[layout.field_bytes + 1]) << 8);
        entry.named = layout.named;
        if (layout.named) {
            for (const auto& pair : dictionary) {
                if (pair.first == entry.block) {
                    entry.name = pair.second;
                    break;
                }
            }
        }
        out.entries.push_back(entry);
    }
    // The writer stores them in whatever order the map iterates; the digest sorts.
    for (size_t i = 1; i < out.entries.size(); ++i) {
        for (size_t j = i; j > 0; --j) {
            const EditEntry& a = out.entries[j - 1];
            const EditEntry& b = out.entries[j];
            const bool ordered = a.x < b.x || (a.x == b.x && (a.y < b.y ||
                                   (a.y == b.y && a.z <= b.z)));
            if (ordered) break;
            std::swap(out.entries[j - 1], out.entries[j]);
        }
    }
    out.parsed = true;
    return out;
}

// The digest's own crc: over the decoded entries, sorted, in a fixed encoding. Two
// files holding the same edits give the same number whatever order or version their
// bytes used. A named file's entries crc their NAME, not the dictionary key, so the
// number survives the data files being reordered -- the point of the dictionary.
inline uint32_t canonical_edit_crc(const std::vector<EditEntry>& entries) {
    std::vector<uint8_t> body;
    body.reserve(entries.size() * 16);
    for (const EditEntry& entry : entries) {
        put_u32(body, static_cast<uint32_t>(entry.x));
        put_u32(body, static_cast<uint32_t>(entry.y));
        put_u32(body, static_cast<uint32_t>(entry.z));
        if (entry.named) {
            // Tagged so a name can never collide with a legacy id of the same
            // bytes; the legacy encoding below is unchanged, so digests of old
            // saves keep their numbers.
            if (!entry.name.empty()) {
                put_u32(body, 1);
                put_u32(body, static_cast<uint32_t>(entry.name.size()));
                body.insert(body.end(), entry.name.begin(), entry.name.end());
            } else {
                put_u32(body, 0);
                put_u32(body, entry.block);
            }
        } else {
            put_u32(body, entry.block);
        }
    }
    return crc32(body.data(), body.size());
}

// `meta ...` one line, or `meta error=... bytes=N` when the file is not a world.meta
// this reader understands. A version above 3 is printed with the version it claims
// and no fields: the game refuses it, and a digest that guessed the fields would hide
// that.
inline std::string format_meta(const std::vector<uint8_t>& bytes) {
    if (bytes.size() < 8) {
        return fmt("meta error=shorter_than_8 bytes=%zu", bytes.size());
    }
    const uint32_t magic = read_u32(bytes.data());
    const uint32_t version = read_u32(bytes.data() + 4);
    if (magic != 0x574F524Cu) {
        return fmt("meta error=bad_magic magic=0x%08X bytes=%zu", magic, bytes.size());
    }
    if (version < 1 || version > 3) {
        return fmt("meta error=unknown_version meta_version=%u bytes=%zu", version, bytes.size());
    }
    size_t at = 8;
    auto need = [&](size_t count) { return at + count * 4 <= bytes.size(); };
    if (!need(1)) return fmt("meta error=truncated meta_version=%u bytes=%zu", version,
                             bytes.size());
    const uint32_t seed = read_u32(bytes.data() + at);
    at += 4;
    if (!need(1)) return fmt("meta error=truncated_at_sea_level meta_version=%u bytes=%zu",
                             version, bytes.size());
    const float sea_level = read_f32(bytes.data() + at);
    at += 4;
    if (version == 1) at += 12;  // base_height, height_scale, mountain_scale
    if (!need(3)) return fmt("meta error=truncated_at_bedrock meta_version=%u bytes=%zu",
                             version, bytes.size());
    const uint32_t bedrock = read_u32(bytes.data() + at);
    at += 4;
    const float cave_threshold = read_f32(bytes.data() + at);
    at += 4;
    const float cave_scale = read_f32(bytes.data() + at);
    at += 4;
    if (version <= 2) at += 28;  // seven dormant continentalness/ocean floats
    if (!need(5)) return fmt("meta error=truncated_at_subsurface meta_version=%u bytes=%zu",
                             version, bytes.size());
    const uint32_t subsurface = read_u32(bytes.data() + at);
    at += 4;
    const float temp = read_f32(bytes.data() + at);
    at += 4;
    const float humidity = read_f32(bytes.data() + at);
    at += 4;
    const float biome = read_f32(bytes.data() + at);
    at += 4;
    const uint32_t chunk_format = read_u32(bytes.data() + at);
    return fmt("meta magic=WORL meta_version=%u seed=%d sea_level=%.6g bedrock=%u"
               " cave_threshold=%.6g cave_scale=%.6g subsurface=%u temp=%.6g humidity=%.6g"
               " biome_size=%.6g chunk_format=%u bytes=%zu",
               version, static_cast<int32_t>(seed), sea_level, bedrock, cave_threshold,
               cave_scale, subsurface, temp, humidity, biome, chunk_format, bytes.size());
}

#include "save_dump_format_inventory.hpp"

// One `chunk ...` line and one `edit ...` line per cell, in a fixed order. The cell
// lines carry LOCAL coordinates: the chunk line above them says which chunk, and a
// caller that wants world cells adds chunk size times the chunk coordinate.
inline std::string format_edit_file(int32_t cx, int32_t cy, int32_t cz,
                                    const std::vector<uint8_t>& bytes) {
    const EditFile file = parse_edit_file(bytes);
    if (!file.parsed) {
        return fmt("chunk %d %d %d error=%s bytes=%zu\n", cx, cy, cz, file.why.c_str(),
                   bytes.size());
    }
    std::string out = fmt("chunk %d %d %d edits=%u version=%u crc=0x%08X file_crc=0x%08X"
                          " crc_ok=%s bytes=%zu\n",
                          cx, cy, cz, file.count, file.version, canonical_edit_crc(file.entries),
                          file.stored_crc, file.crc_ok ? "yes" : "no", bytes.size());
    for (const EditEntry& entry : file.entries) {
        // A named file's cell is its name -- the stable identity across builds;
        // a legacy file's is the positional id it stored.
        const std::string token = entry.named && !entry.name.empty()
            ? entry.name
            : fmt("%u", entry.block);
        out += fmt("edit %d %d %d %s\n", entry.x, entry.y, entry.z, token.c_str());
    }
    return out;
}

#include "save_dump_format_chunkname.hpp"

} // namespace save_dump

#endif // FARLANDS_TOOLS_SAVE_DUMP_FORMAT_HPP
