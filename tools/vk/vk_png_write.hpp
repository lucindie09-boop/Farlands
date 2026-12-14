#ifndef FARLANDS_VK_PNG_WRITE_HPP
#define FARLANDS_VK_PNG_WRITE_HPP

// -----------------------------------------------------------------------------
// A PNG writer, for the makers' Save buttons.
//
// V1 decodes PNGs (`vk_texture_sources.hpp`) and had no way to write one, so a painted skin or
// block face had nowhere to go: the game hands the image to Godot's `Image::save_png`. This is
// the same file, written by hand in the simplest legal form -- RGBA8, no interlacing, and the
// zlib stream made of stored (uncompressed) deflate blocks, so there is no compressor here to
// get wrong. A 64x64 skin is about 4 KB larger than the compressed file would be, which is a
// price a save pressed by a person never notices.
//
// The pixels are row major, top row first, four bytes a texel, exactly the layout
// `farlands::skin::Image` and the block texture reader already use.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>

namespace vk1 {
namespace detail {

// Writes `width` x `height` RGBA8 texels to `path`. A `user://` path is resolved the way the
// rest of V1 resolves it, and the file's own directory is made first. False when the file
// cannot be written; `error` says why.
[[nodiscard]] bool write_png_rgba(const std::string& path, const std::uint8_t* pixels,
                                  int32_t width, int32_t height, std::string* error = nullptr);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_PNG_WRITE_HPP
