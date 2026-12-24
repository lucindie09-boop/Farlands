#ifndef FARLANDS_VK_SKY_IMAGE_HPP
#define FARLANDS_VK_SKY_IMAGE_HPP

// One of the sky's two images, uploaded and ready to sample.
//
// Its own file because `vk_sky.cpp` is the pipeline and the pass, and the image upload is the
// same hundred lines the UI pass uses (`vk_ui_device.cpp`'s `upload_image`): a split that keeps
// both files under the size cap along the line between "what the pass draws" and "how a picture
// reaches the device".
//
// A file that does not decode becomes one white texel rather than a failure, so the descriptor
// the shader reads is always a valid one and a run without `assets/textures/atmosphere` still
// draws a sun and stars, just without their art.

#include "src/client/render/vk_allocator.hpp"

#include <vulkan/vulkan.h>

namespace vk1 {

class Context;

namespace detail {

// Decodes `path` as RGBA8, uploads it as a sampled image and makes its view. False only when a
// Vulkan call fails: a missing or unreadable file is the white texel, with the path named.
[[nodiscard]] bool upload_sky_image(Context& context, const char* path, VkImage& image,
                                    VmaAllocation& allocation, VkImageView& view);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SKY_IMAGE_HPP
