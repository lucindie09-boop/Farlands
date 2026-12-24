#ifndef FARLANDS_VK_MOB_MESH_HPP
#define FARLANDS_VK_MOB_MESH_HPP

// -----------------------------------------------------------------------------
// The rest-pose mesh a mob body is posed from.
//
// One vertex per corner of the model's own triangles, in the model's frame: the position the file
// wrote, the uv it wrote, the face's OUTWARD unit normal at rest (so a limb's turn carries the
// shade with it), the part's step of tint, and which part's matrix moves it. `source` is the
// textured pass's own word: 0 samples the body's skin, 2 is a flat colour (a part whose faces name
// no uv keeps `kMobFlatSkin`, the tint this port drew before the PNG was read).
//
// The mesh is uploaded once per model (`SkinPass::register_mob_mesh`); a frame sends only the
// per-part matrices, so the CPU poses a handful of transforms a body instead of every vertex.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {
namespace detail {

// The most part matrices one body's instance carries. The shader indexes a fixed-size array, so a
// model with more parts is clamped (and says so once) rather than reading past the end.
inline constexpr int32_t kMobMaxParts = 16;

// How many bodies the instance buffer is sized for on its first allocation: a crowd of thousands,
// which no spawn rule reaches. Sizing generously up front is what keeps a body appearing mid-run
// from forcing a reallocation while the GPU may still be reading the old buffer. 800 bytes an
// instance (`vk_skin_pass.hpp`'s `MobInstance`), so this is about 3.2 MB.
inline constexpr int32_t kMobInstanceSlack = 4096;

// The flat tint a part without a uv, or a model without a PNG, is drawn in (`Goblin.png` is a
// greenish brown).
inline constexpr float kMobFlatSkin[3] = {0.62f, 0.58f, 0.42f};

struct MobVertex {
    float x, y, z;      // rest position, the file's own frame
    float u, v;         // OBJ uv; the shader flips v for the PNG
    float nx, ny, nz;   // outward unit normal at rest; zero for a degenerate triangle
    float tint;         // the part's step of shade (`0.86 + 0.14 * (part % 3)`)
    float part;         // index into the body's part matrices
    float r, g, b;      // the flat colour `source` 2 multiplies by
    float source;       // 0 skin, 2 flat colour
};

static_assert(sizeof(MobVertex) == 14 * sizeof(float),
              "MobVertex is read by skin_instanced.vert as 14 tightly packed floats");

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_MESH_HPP
