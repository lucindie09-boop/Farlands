#ifndef FARLANDS_VK_LIQUID_FRAMES_HPP
#define FARLANDS_VK_LIQUID_FRAMES_HPP

// -----------------------------------------------------------------------------
// The world's liquid faces, stepped: one layer of the block array rewritten with the
// strip's next frame, without building the array again.
//
// The strip steps each frame and pushes
// the new layer on into the world array. Before this existed the preset's first frame sat
// in the layer from the array's build until `/texturepack` rebuilt the whole
// thing. This is the missing half: a 16x16 copy into the one
// subresource the liquid's faces sample.
//
// The frames come from the same rule the build used (`render/liquid_texture.hpp`), and the
// play order is `render/liquid_animation.hpp`'s count, so the loop does not stutter at the
// seam. One copy is 1 KB and the image is never re-created.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {

class Context;
class TextureArray;

namespace detail {

// Finds the liquid layers, generates their strips and starts the clock. Called by the
// upload flush; a second call on the same image does nothing, and a fresh image (the
// array was rebuilt) starts over. Returns the number of layers found.
int32_t liquid_frames_begin(Context& context, const TextureArray& array);

// One frame's worth of the clock: steps every strip that is due and copies the frames that
// changed. Returns how many layers were rewritten. A game with no liquid layer returns 0. The
// array is mutable because a layer's write goes through `TextureArray::write_layer`, which
// rebuilds that layer's mip levels and encodes the bytes for the array's format.
int32_t liquid_frames_step(Context& context, TextureArray& array);

// Unmaps and destroys the staging buffer (teardown only).
void liquid_frames_destroy();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LIQUID_FRAMES_HPP
