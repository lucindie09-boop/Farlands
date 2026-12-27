#ifndef FARLANDS_VK_DEBUG_MARKS_HPP
#define FARLANDS_VK_DEBUG_MARKS_HPP

// -----------------------------------------------------------------------------
// The two debug overlays V1 draws in the world: the chunk lattice and the body boxes.
//
// `src/render/debug_marks.hpp` decides the geometry -- which chunk cells are near enough and
// where a body's box sits above its feet -- and this is the adapter that hands the boxes to the
// overlay's one pipeline. Both are off unless a run asks: `--chunk-borders` and `--hitboxes`.
//
// The boxes are drawn with the overlay's own depth test, so a border behind a hill is hidden and
// a body's box is cut by the block in front of it, which is what makes them read as marks in the
// world rather than as a picture over it.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {

class Overlay;

namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


struct Camera;
struct PasteScript;

// How far the lattice reaches, in chunks: a 9x9 square of cells, which is the ring a player can
// see the borders of without the count becoming the frame's cost.
inline constexpr int32_t kBorderRadiusChunks = 4;
// How far above and below the eye the border columns run. A column the whole 1024 blocks tall
// would be a wall of lines; sixteen blocks either way is the cell the player is standing in.
inline constexpr float kBorderReachY = 16.0f;

// Adds this frame's marks to the overlay. `borders` and `hitboxes` are the run's two flags; with
// both false this draws only the paste's ghost, when one is pending. The first frame that draws
// a mark says what it drew, once.
void draw_debug_marks(Overlay& overlay, const Camera& camera, const MobSim& mobs, bool borders,
                      bool hitboxes, const PasteScript* paste = nullptr);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_DEBUG_MARKS_HPP
