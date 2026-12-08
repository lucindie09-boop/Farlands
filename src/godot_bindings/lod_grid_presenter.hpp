#ifndef FARLANDS_LOD_GRID_PRESENTER_HPP
#define FARLANDS_LOD_GRID_PRESENTER_HPP

// The game's half of the far field's presenter seam (lod/lod_presenter.hpp): the
// material every merged level is drawn with, the clip a tile straddling the loaded
// world's edge is cut by, and the camera far plane the horizon needs. All three are
// godot objects, which is exactly why they live here and not in `src/lod`.
//
// What is NOT here: any decision. The grid decides when the clip moved, what radius
// it has and what the far plane has to reach; this carries those to the material and
// the camera and owns the one piece of state only the scene can hold -- the plane the
// camera had before the mode raised it, so the mode can put it back.

#include "lod/lod_presenter.hpp"
#include "render/material_manager.hpp"

#include <godot_cpp/classes/shader_material.hpp>

#include <cstdint>

namespace godot {
class Camera3D;
class Node;
}

namespace VoxelEngine {

class LodGridPresenter : public lod::Presenter {
public:
    // Its own setters, not the interface's: the grid knows nothing about nodes or
    // materials, and the controller is the thing that has both.
    void set_owner(godot::Node* node) { owner = node; }
    void set_material(const godot::Ref<godot::ShaderMaterial>& mat) { material = mat; }
    // Loads the far field's own material once, from the same path the material manager
    // uses, and hands it the albedo array. Owned here rather than asked of the world's
    // material manager because the controller no longer holds a material of any kind:
    // the presenter is where the far field's render state lives now.
    void ensure_material();

    [[nodiscard]] render::MaterialId material_id(render::RenderDevice& device) override;
    void set_clip(const lod::ClipDisc& disc) override;
    void set_water_layer(int32_t layer) override;
    void ensure_far_plane(float blocks) override;
    void restore_far_plane() override;

private:
    // The viewport's active camera, or null outside a world: the far-plane pair is a
    // no-op without one, which is the same answer it gave when the grid asked.
    [[nodiscard]] godot::Camera3D* find_camera() const;

    godot::Node* owner = nullptr;
    godot::Ref<godot::ShaderMaterial> material;
    // Its own loader, not the world's: ResourceLoader caches by path, so this is the same
    // material the rest of the tree draws with.
    MaterialManager material_manager;
    // The far plane the camera had before the mode raised it, and whether it did. The
    // plane is never lowered while the mode is on (a shorter reach costs nothing but a
    // wider depth range), so the value to put back is the one the raise found.
    float camera_far_original = 0.0f;
    bool camera_far_raised = false;
};

} // namespace VoxelEngine

#endif // FARLANDS_LOD_GRID_PRESENTER_HPP
