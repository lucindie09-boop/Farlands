// The game's implementation of the far field's presenter seam: everything the grid
// needs from the scene it draws into, and nothing it decides for itself.
//
// Three jobs, all of them the same three the grid used to do inline through godot
// types (lod_grid_camera.cpp and lod_grid_uniforms.cpp were the files): resolve the
// ShaderMaterial the far field draws with into the device's material id, push the
// inner clip and the water layer into that material when the grid says they moved, and
// hold the camera far plane out to the horizon the mode reaches. The grid keeps the
// change detection, the radius arithmetic and the reach -- those are the mode's, not
// the scene's -- so this file has no state beyond the material, the node, and the far
// plane a raise found.

#include "godot_bindings/lod_grid_presenter.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/rid.hpp>
#include <godot_cpp/variant/vector2.hpp>

namespace VoxelEngine {

using namespace godot;

void LodGridPresenter::ensure_material() {
    // The same call the world's material manager makes, through an instance of its own:
    // ResourceLoader caches by path, so this is the same ShaderMaterial the rest of the
    // tree uses, and the texture-array parameter it sets is idempotent.
    set_material(material_manager.get_lod_grid_material());
}

render::MaterialId LodGridPresenter::material_id(render::RenderDevice& device) {
    // Asked again here, not only at attach: the texture array the material needs is
    // built by the render side and may not exist yet when the world first attaches, so
    // a merge is the moment to catch up. `get_lod_grid_material` caches, so this is a
    // validity check after the first load.
    if (material.is_null()) ensure_material();
    if (material.is_null()) return render::kInvalidMaterial;
    // The device owns materials as ids and mints them from whatever the engine calls a
    // material; the RID is that handle. One map lookup per merge is the whole cost, and
    // no id is kept here, so a device that changes does not inherit a stale one.
    RID rid = material->get_rid();
    return device.register_material(&rid);
}

void LodGridPresenter::set_clip(const lod::ClipDisc& disc) {
    if (material.is_null()) return;
    // The far field's inner boundary is the loaded world's DISC while the tiles are a
    // square lattice that does not move, so clipping in the fragment stage is what
    // reconciles the two: a tile straddling the edge is built once and stays correct as
    // the player walks across it. The radius arrives already carrying the overlap the
    // grid chose against the world's drawn edge; it is not re-derived here.
    material->set_shader_parameter("clip_center", Vector2(disc.centre_x, disc.centre_z));
    material->set_shader_parameter("clip_radius", static_cast<float>(disc.radius_blocks));
}

void LodGridPresenter::set_water_layer(int32_t layer) {
    if (material.is_null()) return;
    // The liquid quad's texture-array layer, which the shader uses as its water flag
    // (see assets/shaders/lod_grid.gdshader). It cannot be a constant in the shader: the
    // layer is an index into an array built from the loaded texture pack, so the same
    // block gets a different index under a different pack.
    material->set_shader_parameter("water_layer", static_cast<float>(layer));
}

Camera3D* LodGridPresenter::find_camera() const {
    if (owner == nullptr) return nullptr;
    Viewport* viewport = owner->get_viewport();
    return viewport != nullptr ? viewport->get_camera_3d() : nullptr;
}

void LodGridPresenter::ensure_far_plane(float blocks) {
    Camera3D* camera = find_camera();
    if (camera == nullptr) return;
    // The camera's far plane has to reach the horizon, or the horizon is not there:
    // godot's default is 4000 blocks, and the outer rings past it would be clipped away
    // -- geometry the mode spent quads on, invisible, with the reach setting's top half
    // doing nothing. The plane is raised to what the mode needs and never lowered while
    // it is on: a shorter reach leaves it where it was, which costs nothing but a wider
    // depth range, and re-raising would otherwise have to remember a second value.
    if (!camera_far_raised) {
        const float current = static_cast<float>(camera->get_far());
        if (blocks <= current) return;  // godot's own plane already reaches it
        camera_far_original = current;
        camera_far_raised = true;
    }
    if (blocks > static_cast<float>(camera->get_far())) camera->set_far(blocks);
}

void LodGridPresenter::restore_far_plane() {
    if (!camera_far_raised) return;
    camera_far_raised = false;
    Camera3D* camera = find_camera();
    if (camera != nullptr) camera->set_far(camera_far_original);
}

} // namespace VoxelEngine
