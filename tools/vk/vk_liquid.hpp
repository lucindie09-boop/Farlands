#ifndef FARLANDS_VK_LIQUID_HPP
#define FARLANDS_VK_LIQUID_HPP

// -----------------------------------------------------------------------------
// Liquid art in V1: the procedural strip, its playback, and the bucket.
//
// The simulation, the three presets and their clamps are the game's own
// (`render/liquid_texture.hpp`, `render/liquid_texture_settings.hpp`), and the playback
// count is `render/liquid_animation.hpp`. What is here is the two things the adapter
// owns: running a preset once and saving its strip, and the bucket's fill on the world.
//
// The strip is saved as one file per liquid under `user://liquids/`: a small little-endian
// header (magic, width, frames, looped, frame_time) then the RGBA rows. The game saved a
// PNG strip; V1 has no image encoder, so the pixels are written raw and the header says
// how to read them. A tool that wants a PNG can convert this file; nothing in the game
// reads it yet.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>

namespace VoxelEngine {
class BlockEditor;
class Inventory;
}

namespace vk1 {
namespace detail {

struct Camera;
struct AimResult;

// `--liquid-demo <water|lava|acid>`: generate one preset's strip at 16x16, save it under
// `user://liquids`, and play it for two cycles with the animator's own seam rule, printed.
// Headless: no window, no GPU.
int run_liquid_demo(const char* style_name, const std::string& user_dir);

// `--fill-demo`: pour a water source at the aimed cell and fill it back with the bucket
// rule, through the editor's own write path and the real item table. The inventory is
// given the filled bucket in the selected slot, so the held item changes as it would.
bool run_fill_demo(VoxelEngine::BlockEditor& editor, const Camera& camera,
                   VoxelEngine::Inventory& inventory);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LIQUID_HPP
