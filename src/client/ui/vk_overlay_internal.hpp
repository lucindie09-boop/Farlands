#ifndef FARLANDS_VK_OVERLAY_INTERNAL_HPP
#define FARLANDS_VK_OVERLAY_INTERNAL_HPP

// -----------------------------------------------------------------------------
// The break crack's geometry, built from the game's own pictures.
//
// `vk_overlay.cpp` is the pipeline and the draw; this is the data behind one of its
// two marks. The game's crack is ten 16x16 pictures
// (`assets/textures/animated/l0_sprite_01..10.png`, loaded by
// `src/godot_bindings/block_break_overlay.cpp`), one per stage, drawn over the block
// being mined. V1 draws them the same way the outline is drawn -- as flat geometry
// pushed into the overlay's own vertex buffer -- which is why the stage's opaque texels
// become small quads instead of a textured face.
//
// Reading the picture and emitting its own pixels keeps V1's crack the game's crack: a
// second crack pattern drawn to look similar would drift the moment either side's art
// changed.
//
// Split out of `vk_overlay.cpp`, which is at its line cap; the functions are the ones
// that file would have carried.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>

namespace vk1 {

// The overlay's vertex: position xyz then colour rgba, 28 bytes. Shared by the buffer's
// upload in vk_overlay.cpp and the geometry pushed in vk_overlay_marks.cpp.
inline constexpr uint32_t kFloatsPerVertex = 7;

// The SPIR-V loader `build_pipelines` (vk_overlay_path.cpp) uses for both shaders.
[[nodiscard]] VkShaderModule overlay_load_shader(VkDevice device, const std::string& path);

namespace overlay_crack {

// Reads the ten pictures and fills one position list (xyz triplets) and one index list
// per stage, in `VoxelEngine::kBreakStages` order. A picture that cannot be read leaves
// its stage empty and is named on stderr, so a missing texture is a log line rather than
// an invisible crack. Returns how many stages loaded.
int32_t load(std::vector<std::vector<float>>& positions,
             std::vector<std::vector<uint32_t>>& indices);

} // namespace overlay_crack
} // namespace vk1

#endif // FARLANDS_VK_OVERLAY_INTERNAL_HPP
