#ifndef FARLANDS_LOD_PRESENTER_HPP
#define FARLANDS_LOD_PRESENTER_HPP

// The engine side of the far field, as the far field is allowed to see it.
//
// `LodGrid` owns the tiles, the sampling and the merge, and all of that is the
// engine's own business only in one respect: what it is DRAWN with and INTO. The
// material, the camera whose far plane has to reach the horizon, and the shader
// parameters the inner clip is pushed through were godot types living in the grid's
// header -- which is what kept `src/lod` out of the engine-free set even after its
// rendering had moved behind `render::RenderDevice`.
//
// This header is that seam. A presenter is the scene the grid draws into: the game
// implements it over a node and a ShaderMaterial
// (`godot_bindings/lod_grid_presenter.cpp`), and a build with no engine passes
// nullptr, which the grid reads as "nothing can be drawn" and acts on by not
// scheduling tiles -- the same reading it gives a null thread pool.

#include "render/render_device.hpp"

#include <cstdint>

namespace VoxelEngine {
namespace lod {

// The disc the fragment stage clips the tiles against: the loaded world's own DRAWN
// radius, centred on the player. A tile straddling the edge is built once and stays
// correct as the player walks across it, which is why this is a shader parameter and
// not a reason to drop whole tiles.
struct ClipDisc {
    float centre_x = 0.0f;
    float centre_z = 0.0f;
    int32_t radius_blocks = 0;
};

class Presenter {
public:
    virtual ~Presenter() = default;

    // The material every merged level is drawn with, as an id the device mints. The
    // device is passed because the ids are the device's: a call site that holds the
    // engine's own material registers it and hands the id back (one map lookup per
    // merge, and no id kept across a device change).
    [[nodiscard]] virtual render::MaterialId material_id(render::RenderDevice& device) = 0;

    // Push the clip disc. Called on a change only -- a shader parameter write dirties
    // the material, so the grid decides when and this only carries it.
    virtual void set_clip(const ClipDisc& disc) = 0;

    // Push the texture-array layer that marks a liquid quad. The layer is an index
    // into an array built from the loaded texture pack, so it cannot be a constant in
    // the shader and it changes when the pack does. Also called on a change only.
    virtual void set_water_layer(int32_t layer) = 0;

    // Raise the view camera's far plane to reach `blocks` blocks, remembering what it
    // was if this is the raise that changes it; `restore_far_plane` puts that value
    // back when the mode goes off. The policy lives here rather than in the grid
    // because only the scene can read the plane it starts at: the plane is raised
    // while the reach needs it and never lowered while it is on, since a shorter
    // reach costs nothing but a wider depth range.
    virtual void ensure_far_plane(float blocks) = 0;
    virtual void restore_far_plane() = 0;
};

} // namespace lod
} // namespace VoxelEngine

#endif // FARLANDS_LOD_PRESENTER_HPP
