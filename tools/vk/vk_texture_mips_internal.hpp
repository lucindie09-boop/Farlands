#ifndef FARLANDS_VK_TEXTURE_MIPS_INTERNAL_HPP
#define FARLANDS_VK_TEXTURE_MIPS_INTERNAL_HPP

// The block array's two format chores, shared between the three files that do them:
// `vk_texture_mips.cpp` (the chain, the upload), `vk_texture_mips_bc1.cpp` (the encoder) and
// `vk_texture_mips_format.cpp` (the `TextureArray` methods the Render page's rows drive).
//
// Nothing outside those three includes this: `ArrayFormat` in vk_texture_mips.hpp is the
// public half, and it is all a caller needs.

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace vk1 {
class Context;
struct ArrayFormat;

namespace texture_mips {

// How many levels a `size`-square layer has: every halving down to one texel, or down to the
// 4x4 a BC1 block can address when the array is compressed (a block-compressed image may not
// have a level smaller than its block).
uint32_t level_count(uint32_t size, bool compressed);

// Halves the resolution by averaging each 2x2 of `src`. Alpha is averaged with the colour,
// because the terrain shader cuts out on it: a plant's silhouette must not thicken or thin as
// the level gets smaller.
void downsample(const uint8_t* src, uint32_t size, uint8_t* dst, uint32_t half);

// One layer's pixels at one level, in the array's storage format: level 0's art downsampled
// `level` times, then BC1-encoded when the format asks for it. Used by a caller that rewrites
// a single layer (the liquid strip's next frame) and so has the layer's own art, not the whole
// array's.
bool layer_level_bytes(const uint8_t* rgba, const ArrayFormat& format, uint32_t level,
                       std::vector<uint8_t>& out);

// The whole array in level-major order: every layer's level 0, then every layer's level 1, and
// so on. `regions` places each level's run of layers, so one buffer copy per level is enough.
bool build_array_levels(const std::vector<uint8_t>& rgba_layers, const ArrayFormat& format,
                        std::vector<uint8_t>& bytes,
                        std::vector<VkBufferImageCopy>& regions);

// Copies `bytes` into `image` at `regions`, taking the `first_layer`/`layer_count` band of
// `level_count` levels out of the shader's read layout and putting it back. One submit, waited
// on: this is a load-time upload and a once-a-hold-time liquid frame, never a frame-path call.
// `from_undefined` is true for an image that has just been created: its old layout is the
// undefined one, and naming SHADER_READ_ONLY there would be a transition from a layout the
// image was never in.
bool upload_array_copies(Context& context, VkImage image, uint32_t first_layer,
                         uint32_t layer_count, uint32_t level_count,
                         const std::vector<uint8_t>& bytes,
                         const std::vector<VkBufferImageCopy>& regions,
                         bool from_undefined = false);

// Whether this device can sample the format at all, which is what decides whether the
// Compression row's BC1 is possible here or the array stays uncompressed.
bool format_is_samplable(Context& context, VkFormat format);

// BC1 for one `size`-square level in 4x4 blocks; `size` must be a multiple of 4. A block with
// any texel below the 0.5 alpha the terrain shader discards is encoded in BC1's three-colour
// mode, whose fourth index is transparent, so foliage keeps its silhouette; every other block
// uses the four-colour mode and keeps four shades.
bool encode_bc1(const uint8_t* rgba, uint32_t size, std::vector<uint8_t>& out);

} // namespace texture_mips
} // namespace vk1

#endif // FARLANDS_VK_TEXTURE_MIPS_INTERNAL_HPP
