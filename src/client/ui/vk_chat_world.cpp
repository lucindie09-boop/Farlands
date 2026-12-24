// The chat's world answers. See vk_chat_world.hpp.

#include "src/client/ui/vk_chat_world.hpp"

#include "core/block_types.hpp"
#include "src/client/ui/vk_crosshair_target.hpp"
#include "ui/spike_log.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

namespace vk1 {
namespace detail {
namespace chat_world {

namespace {

std::string number(double value, int places) {
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", places, value);
    return text;
}

// --- the PNG writer ----------------------------------------------------------------------
//
// `/testicons` writes one file a block, and V1 has no image library: the capture path writes
// BMP. A PNG is a header, a zlib stream and three CRCs, and a zlib stream may hold its bytes
// uncompressed (a "stored" deflate block), so the writer below is the whole format without a
// compressor. The files are larger than a compressed PNG and identical to it as pictures.

uint32_t crc32_of(const uint8_t* data, size_t count) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < count; ++i) {
        crc ^= data[i];
        for (int32_t bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1u) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

uint32_t adler32_of(const uint8_t* data, size_t count) {
    uint32_t a = 1;
    uint32_t b = 0;
    for (size_t i = 0; i < count; ++i) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16u) | a;
}

void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>((value >> 24u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
}

void put_chunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& body) {
    put_u32(out, static_cast<uint32_t>(body.size()));
    std::vector<uint8_t> crc_input;
    crc_input.reserve(4 + body.size());
    for (int32_t i = 0; i < 4; ++i) crc_input.push_back(static_cast<uint8_t>(type[i]));
    crc_input.insert(crc_input.end(), body.begin(), body.end());
    out.insert(out.end(), crc_input.begin(), crc_input.end());
    put_u32(out, crc32_of(crc_input.data(), crc_input.size()));
}

// A zlib stream of stored blocks: the two-byte header, the rows, and the adler checksum.
std::vector<uint8_t> stored_zlib(const std::vector<uint8_t>& raw) {
    std::vector<uint8_t> out{0x78, 0x01};
    size_t at = 0;
    while (at < raw.size()) {
        const size_t take = std::min<size_t>(65535, raw.size() - at);
        const bool last = at + take >= raw.size();
        out.push_back(last ? 1 : 0);
        out.push_back(static_cast<uint8_t>(take & 0xFFu));
        out.push_back(static_cast<uint8_t>((take >> 8u) & 0xFFu));
        out.push_back(static_cast<uint8_t>((~take) & 0xFFu));
        out.push_back(static_cast<uint8_t>(((~take) >> 8u) & 0xFFu));
        out.insert(out.end(), raw.begin() + static_cast<std::ptrdiff_t>(at),
                   raw.begin() + static_cast<std::ptrdiff_t>(at + take));
        at += take;
    }
    put_u32(out, adler32_of(raw.data(), raw.size()));
    return out;
}

// One 16x16 RGBA icon, written as a PNG. `rgb` is the block's own colour, 0..1.
bool write_png(const std::filesystem::path& path, const float rgb[3]) {
    constexpr int32_t kSide = 16;
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(kSide) * (1 + 4 * kSide));
    for (int32_t y = 0; y < kSide; ++y) {
        raw.push_back(0);  // the row's filter: none
        for (int32_t x = 0; x < kSide; ++x) {
            // A flat cube: a dark border, a lit top and a shaded bottom. The game's icon is a
            // turning cube rendered offscreen; this is the same block as one still picture.
            float shade = 0.75f + 0.25f * (1.0f - static_cast<float>(y) / (kSide - 1));
            if (x == 0 || y == 0 || x == kSide - 1 || y == kSide - 1) shade = 0.45f;
            for (int32_t c = 0; c < 3; ++c) {
                const float value = rgb[c] * shade;
                raw.push_back(static_cast<uint8_t>(value <= 0.0f ? 0.0f
                                                  : (value >= 1.0f ? 255.0f : value * 255.0f)));
            }
            raw.push_back(255);
        }
    }
    std::vector<uint8_t> png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<uint8_t> header;
    put_u32(header, kSide);
    put_u32(header, kSide);
    header.push_back(8);  // bits a channel
    header.push_back(6);  // RGBA
    header.push_back(0);  // deflate
    header.push_back(0);  // the adaptive filter set
    header.push_back(0);  // no interlace
    put_chunk(png, "IHDR", header);
    put_chunk(png, "IDAT", stored_zlib(raw));
    put_chunk(png, "IEND", {});
    std::ofstream file(path, std::ios::binary);
    if (!file) return false;
    file.write(reinterpret_cast<const char*>(png.data()),
               static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(file);
}

} // namespace

std::string risen(double rise, int32_t cell_x, int32_t cell_y, int32_t cell_z, bool placed) {
    if (!placed) {
        return "Rose " + number(rise, 1) +
               " blocks (that cell is taken, so nothing was placed)";
    }
    return "Rose " + number(rise, 1) + " blocks, glass at (" + std::to_string(cell_x) + ", " +
           std::to_string(cell_y) + ", " + std::to_string(cell_z) + ")";
}

std::string time_set(const std::string& form, double day_time) {
    return "Time set to " + form + " (day_time " + number(day_time, 2) + ")";
}

std::string time_speed(double multiplier, double day_seconds, double was_seconds) {
    return "Day speed " + number(multiplier, 2) + "x: a full day takes " +
           number(day_seconds, 1) + "s (was " + number(was_seconds, 1) + "s).";
}

std::string spikes_on(int32_t bodies) {
    // The threshold is the rule's own, so the sentence cannot drift from what the logger does.
    return "Spike logging on: a line per frame over " +
           number(farlands::ui::spike_log::kRatio, 1) + "x the median and +" +
           number(farlands::ui::spike_log::kMinExtraMs, 1) + " ms, into " +
           farlands::ui::spike_log::kPath + " (" + std::to_string(bodies) + " bodies).";
}

std::string spikes_off(const std::string& summary) {
    return "Spike logging off. " + summary;
}

std::string biome_found(const std::string& name, int32_t x, int32_t y, int32_t z) {
    return "The nearest " + name + " is at (" + std::to_string(x) + ", " + std::to_string(y) +
           ", " + std::to_string(z) + "). Click to teleport.";
}

std::string biome_none(const std::string& name, int32_t radius) {
    return "Could not find " + name + " within " + std::to_string(radius) + " blocks.";
}

std::string biome_gave_up(const std::string& name, int32_t searched) {
    return "Could not find " + name + " nearby - the search gave up after " +
           std::to_string(searched) + " blocks.";
}

std::string biome_unknown(const std::string& name) {
    return "Unknown biome: " + name + " (ocean, hills, plains)";
}

std::string mobs_cleared(int32_t count) {
    return "Cleared " + std::to_string(count) + " mob" + (count == 1 ? "" : "s");
}

std::string pack_active(const std::string& name) { return "Texture pack activated: " + name; }

std::string pack_cleared() { return "Texture pack cleared (built-in textures)"; }

std::string pack_unknown(const std::string& name) {
    return "Unknown texture pack: " + name + " (use /texturepack to list)";
}

bool answer_is_failure(const std::string& line) {
    for (const char* prefix : kErrorPrefixes) {
        if (line.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

std::string pack_list(const std::vector<std::string>& names) {
    if (names.empty()) {
        return "No texture packs installed (check user://packs/). Built-in textures active.";
    }
    std::string text = "Installed texture packs:";
    for (const std::string& name : names) {
        text += "\n  - " + name;
    }
    text += "\nUse /texturepack <name> to activate, /texturepack off to clear.";
    return text;
}

std::string squished(double amount) {
    if (!(amount > 0.0)) {
        return "World bend off: the ground is flat again.";
    }
    return "World bend " + number(amount, 2) + " (on)";
}

std::string icons_written(int32_t count, const std::string& folder) {
    return "Wrote " + std::to_string(count) + " block icon(s) to " + folder;
}

std::string icons_failed(const std::string& why) {
    return "No icons written: " + why;
}

int32_t write_block_icons(const std::string& folder, std::string& why) {
    const std::filesystem::path root{folder};
    std::error_code code;
    std::filesystem::create_directories(root, code);
    if (!std::filesystem::is_directory(root, code)) {
        why = "cannot make " + folder;
        return 0;
    }
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const size_t blocks = registry.get_count();
    if (blocks <= 1) {
        why = "no block table is loaded";
        return 0;
    }
    int32_t written = 0;
    for (size_t id = 1; id < blocks; ++id) {
        const VoxelEngine::BlockType& type =
            registry.get_block(static_cast<VoxelEngine::BlockID>(id));
        if (type.name == nullptr) continue;
        float rgb[3] = {0.5f, 0.5f, 0.5f};
        // The reticle's own sample: the block's texture layer when the array is loaded, and a
        // stable colour from its name when it is not. An icon is never blank.
        (void)aim_colour(static_cast<int32_t>(id), rgb);
        std::string name = type.name;
        for (char& c : name) {
            const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                              (c >= '0' && c <= '9') || c == '_' || c == '-';
            if (!safe) c = '_';
        }
        if (write_png(root / (name + ".png"), rgb)) ++written;
    }
    if (written == 0) why = "the files could not be written";
    return written;
}

} // namespace chat_world
} // namespace detail
} // namespace vk1
