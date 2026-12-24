#ifndef FARLANDS_VK_TEXTURE_MIPS_HPP
#define FARLANDS_VK_TEXTURE_MIPS_HPP

// -----------------------------------------------------------------------------
// How the block array's layers are stored: the mip chain the Render page's Mipmaps row asks
// for, and the BC1 storage its Compression row asks for.
//
// The game does both on the CPU before it creates its array
// (`src/render/texture_array_generator.cpp`: `normalize_mipmaps` calls `Image::generate_mipmaps`
// and `apply_compression` calls `Image::compress(S3TC)` on each 16x16 layer). V1's layers arrive
// as plain RGBA8 bytes from `vk_texture_sources.cpp`, so the same two steps are done here and the
// picture is still uploaded once, at load, in one buffer.
//
// One `ArrayFormat` travels through the build, the reload and the settings rows, so the array
// that is created and the sampler that reads it can never describe different formats.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace vk1 {

class Context;

struct ArrayFormat {
    // One texel grid for every layer, and one layer per value a chunk vertex's texture byte can
    // hold: the array `vk_texture.cpp` fills.
    uint32_t size = 16;
    uint32_t count = 256;
    // BC1 (`VK_FORMAT_BC1_RGBA_SRGB_BLOCK`) instead of `R8G8B8A8_SRGB`: a quarter of the bytes,
    // and the 1-bit alpha BC1 keeps is exactly the 0.5 cutout the chunk shader applies.
    bool compressed = false;
    // The chain, or only level 0. A chain that is built but not sampled costs one upload at
    // load and nothing a frame.
    bool mipmaps = true;

    // The levels this format actually has: 5 for a 16 px uncompressed layer, 3 for BC1, 1 when
    // the chain is off.
    [[nodiscard]] uint32_t levels() const noexcept;
    [[nodiscard]] VkFormat format() const noexcept;
    // The bytes every layer of `level` takes in this format, at that level's own size.
    [[nodiscard]] VkDeviceSize level_bytes(uint32_t level) const noexcept;
};

// Builds one array image from RGBA8 layers -- every level, in this format -- and leaves it in
// `SHADER_READ_ONLY_OPTIMAL`. `format` is taken by reference because a device that cannot sample
// BC1 downgrades it in place, and the caller's sampler has to follow: a compressed image no one
// can sample is a black world, and the row is not worth that.
bool create_array_image(Context& context, ArrayFormat& format,
                        const std::vector<uint8_t>& rgba_layers, VkImage& image,
                        VmaAllocation& allocation, VkImageView& view);

} // namespace vk1

#endif // FARLANDS_VK_TEXTURE_MIPS_HPP
