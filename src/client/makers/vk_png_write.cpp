// The PNG writer. See vk_png_write.hpp: one IHDR, one IDAT of stored deflate blocks, one IEND,
// and the two checksums the format asks for (CRC-32 a chunk, Adler-32 the stream).

#include "src/client/makers/vk_png_write.hpp"

#include "src/client/platform/vk_platform.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The format's own CRC-32, table built once.
const std::array<std::uint32_t, 256>& crc_table() {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> out{};
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t c = n;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) != 0u ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            out[n] = c;
        }
        return out;
    }();
    return table;
}

std::uint32_t crc32_of(const std::uint8_t* data, std::size_t size) {
    const std::array<std::uint32_t, 256>& table = crc_table();
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i) {
        c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

std::uint32_t adler32_of(const std::uint8_t* data, std::size_t size) {
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (std::size_t i = 0; i < size; ++i) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24));
    out.push_back(static_cast<std::uint8_t>(value >> 16));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

void put_chunk(std::vector<std::uint8_t>& out, const char type[5],
               const std::vector<std::uint8_t>& body) {
    put_u32(out, static_cast<std::uint32_t>(body.size()));
    std::vector<std::uint8_t> typed;
    typed.reserve(4 + body.size());
    for (int i = 0; i < 4; ++i) typed.push_back(static_cast<std::uint8_t>(type[i]));
    typed.insert(typed.end(), body.begin(), body.end());
    out.insert(out.end(), typed.begin(), typed.end());
    put_u32(out, crc32_of(typed.data(), typed.size()));
}

// A zlib stream of stored blocks: the two-byte header with no preset dictionary, then blocks
// that are at most 65535 bytes of raw data each, then Adler-32 of the uncompressed bytes.
std::vector<std::uint8_t> deflate_stored(const std::vector<std::uint8_t>& raw) {
    std::vector<std::uint8_t> out;
    out.reserve(raw.size() + raw.size() / 65535u * 5u + 16u);
    out.push_back(0x78);  // CM = deflate, CINFO = 7 (32K window)
    out.push_back(0x01);  // no preset dictionary, fastest compression level flag
    std::size_t offset = 0;
    do {
        const std::size_t take = std::min<std::size_t>(65535u, raw.size() - offset);
        const bool last = offset + take == raw.size();
        out.push_back(last ? 1 : 0);
        out.push_back(static_cast<std::uint8_t>(take & 0xFFu));
        out.push_back(static_cast<std::uint8_t>((take >> 8) & 0xFFu));
        const std::uint16_t inverse = static_cast<std::uint16_t>(~take);
        out.push_back(static_cast<std::uint8_t>(inverse & 0xFFu));
        out.push_back(static_cast<std::uint8_t>((inverse >> 8) & 0xFFu));
        out.insert(out.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset),
                   raw.begin() + static_cast<std::ptrdiff_t>(offset + take));
        offset += take;
    } while (offset < raw.size());
    put_u32(out, adler32_of(raw.data(), raw.size()));
    return out;
}

// `user://` becomes a real path: the platform's answer when it has one, and the plain `userdata/`
// the headless demos use when it does not.
std::string real_path(const std::string& path) {
    const std::string prefix = "user://";
    if (path.rfind(prefix, 0) != 0) return path;
    std::string resolved;
    if (const VkPlatform* platform = VkPlatform::installed(); platform != nullptr) {
        resolved = platform->resolve("user://");
    }
    if (resolved.empty() || resolved.rfind(prefix, 0) == 0) {
        resolved = "userdata/";
    } else if (resolved.back() != '/' && resolved.back() != '\\') {
        resolved += '/';
    }
    return resolved + path.substr(prefix.size());
}

}  // namespace

bool write_png_rgba(const std::string& path, const std::uint8_t* pixels, int32_t width,
                    int32_t height, std::string* error) {
    if (pixels == nullptr || width <= 0 || height <= 0) {
        if (error != nullptr) *error = "no image";
        return false;
    }
    const std::string real = real_path(path);
    std::error_code code;
    const std::filesystem::path parent = std::filesystem::path(real).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, code);

    // The raw stream: one filter byte (0, no filter) before each row's texels.
    std::vector<std::uint8_t> raw;
    const std::size_t row_bytes = static_cast<std::size_t>(width) * 4u;
    raw.reserve((row_bytes + 1u) * static_cast<std::size_t>(height));
    for (int32_t y = 0; y < height; ++y) {
        raw.push_back(0);
        const std::uint8_t* row = pixels + static_cast<std::size_t>(y) * row_bytes;
        raw.insert(raw.end(), row, row + row_bytes);
    }

    std::vector<std::uint8_t> file = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<std::uint8_t> header;
    put_u32(header, static_cast<std::uint32_t>(width));
    put_u32(header, static_cast<std::uint32_t>(height));
    header.push_back(8);  // bit depth
    header.push_back(6);  // colour type: RGBA
    header.push_back(0);  // compression: deflate
    header.push_back(0);  // filter method
    header.push_back(0);  // no interlace
    put_chunk(file, "IHDR", header);
    put_chunk(file, "IDAT", deflate_stored(raw));
    put_chunk(file, "IEND", {});

    std::ofstream out(real, std::ios::binary | std::ios::trunc);
    if (!out) {
        if (error != nullptr) *error = "cannot open " + real;
        return false;
    }
    out.write(reinterpret_cast<const char*>(file.data()),
              static_cast<std::streamsize>(file.size()));
    if (!out.good()) {
        if (error != nullptr) *error = "cannot write " + real;
        return false;
    }
    return true;
}

}  // namespace detail
}  // namespace vk1
