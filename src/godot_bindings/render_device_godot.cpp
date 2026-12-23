#include "render_device_godot.hpp"

#include "render_device_godot_surface.hpp"

#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cassert>
#include <cstdio>
#include <cstring>
#include <utility>

using godot::Array;
using godot::BitField;
using godot::Dictionary;
using godot::RID;
using godot::RenderingServer;
using godot::Transform3D;
using godot::Vector3;

namespace VoxelEngine {
namespace {

godot::AABB box_from(const render::Bounds& bounds) {
    const Vector3 center(bounds.center[0], bounds.center[1], bounds.center[2]);
    const Vector3 half(bounds.half_extents[0], bounds.half_extents[1], bounds.half_extents[2]);
    return godot::AABB(center - half, half * 2.0f);
}

} // namespace

GodotRenderDevice::GodotRenderDevice(RID scenario)
    : scenario_(std::move(scenario)), frame_thread_(std::this_thread::get_id()) {
    // Slot 0 is never handed out, so an all-zero handle is invalid and an
    // all-zero ChunkRenderData means "nothing on the GPU" without a second flag.
    meshes_.push_back(Slot{});
    drawables_.push_back(Slot{});
}

GodotRenderDevice::~GodotRenderDevice() {
    // The shutdown check. A slot still live here is a mesh or an instance the
    // engine still holds at teardown: a handle a shutdown path dropped. No test
    // drives that path (a scene reload, a world swap, the editor quitting), which
    // is why it is one line at the one moment the counts are still exact, rather
    // than a probe. Both tables are named because both are freed below: the two
    // numbers say whether it was one straggler or a whole traversal's worth.
    //
    // Checked before the server guard, deliberately: if the server is already gone
    // there is nothing below to free, so the leak is the only thing left to say.
    // `materials_` is not counted. It is a registry of RIDs the call sites' own
    // ShaderMaterials hold, so a populated one at shutdown is normal and would
    // make this line fire on every clean exit.
    const uint32_t mesh_count = live_meshes();
    const uint32_t drawable_count = live_drawables();
    if (mesh_count != 0 || drawable_count != 0) {
        char message[192];
        std::snprintf(message, sizeof(message),
                      "GodotRenderDevice destroyed with %u live meshes and %u live drawables: a "
                      "handle was leaked and is being freed at teardown",
                      mesh_count, drawable_count);
        godot::UtilityFunctions::push_error(godot::String(message));
    }

    // Freeing here is the last resort for a shutdown path that dropped a handle.
    // It is not a substitute for the explicit frees (the interface has no owner
    // to run this), and a test that asserts no_live_handles() catches the leak
    // long before teardown.
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return;
    for (Slot& slot : meshes_) {
        if (slot.live) rs->free_rid(slot.rid);
    }
    for (Slot& slot : drawables_) {
        if (slot.live) rs->free_rid(slot.rid);
    }
}

// ---------------------------------------------------------------------------
// Lifetime
// ---------------------------------------------------------------------------
render::MeshHandle GodotRenderDevice::create_mesh() {
    check_thread();
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return render::MeshHandle{};

    uint32_t index = 0;
    if (!mesh_free_.empty()) {
        index = mesh_free_.back();
        mesh_free_.pop_back();
        meshes_[index].rid = rs->mesh_create();
        meshes_[index].surfaces = 0;
        ++meshes_[index].generation;
        meshes_[index].live = true;
    } else {
        Slot slot;
        slot.rid = rs->mesh_create();
        slot.generation = 1;
        slot.live = true;
        meshes_.push_back(slot);
        index = static_cast<uint32_t>(meshes_.size() - 1);
    }
    return render::MeshHandle{index, meshes_[index].generation};
}

render::DrawableHandle GodotRenderDevice::create_drawable() {
    check_thread();
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return render::DrawableHandle{};

    uint32_t index = 0;
    if (!drawable_free_.empty()) {
        index = drawable_free_.back();
        drawable_free_.pop_back();
        ++drawables_[index].generation;
        drawables_[index].live = true;
    } else {
        Slot slot;
        slot.generation = 1;
        slot.live = true;
        drawables_.push_back(slot);
        index = static_cast<uint32_t>(drawables_.size() - 1);
    }
    // The instance is created only now, not at slot construction: a destroyed
    // slot keeps no RID, so a reused slot cannot hand out the old one.
    drawables_[index].rid = rs->instance_create();
    if (scenario_.is_valid()) {
        rs->instance_set_scenario(drawables_[index].rid, scenario_);
    }
    return render::DrawableHandle{index, drawables_[index].generation};
}

void GodotRenderDevice::set_scenario(const RID& scenario) {
    if (scenario == scenario_) return;
    scenario_ = scenario;
    // A drawable takes the scenario when it is created, so the ones already out
    // are still in the old world. This is the only place that has to know it.
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return;
    for (const Slot& slot : drawables_) {
        if (slot.live) rs->instance_set_scenario(slot.rid, scenario_);
    }
}

void GodotRenderDevice::destroy_mesh(render::MeshHandle mesh) {
    const Slot* slot = find_mesh(mesh);
    if (slot == nullptr) return;  // stale generation: dropped, not freed
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return;
    Slot& live = meshes_[mesh.index];
    rs->free_rid(live.rid);
    live.rid = RID();
    live.live = false;
    ++live.generation;
    mesh_free_.push_back(mesh.index);
}

void GodotRenderDevice::destroy_drawable(render::DrawableHandle drawable) {
    const Slot* slot = find_drawable(drawable);
    if (slot == nullptr) return;
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return;
    Slot& live = drawables_[drawable.index];
    rs->free_rid(live.rid);
    live.rid = RID();
    live.live = false;
    ++live.generation;
    drawable_free_.push_back(drawable.index);
}

// ---------------------------------------------------------------------------
// Mesh
// ---------------------------------------------------------------------------
uint32_t GodotRenderDevice::add_surface(render::MeshHandle mesh, const render::SurfaceView& surface) {
    const Slot* slot = find_mesh(mesh);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return UINT32_MAX;

    // The arrays and the format bitfield come from render_device_godot_surface.cpp:
    // they are decided by the SURFACE (a chunk's quantised streams and the far
    // field's float ones do not agree), and that half is pure translation. The
    // false return is a surface with no position stream, which the server accepts
    // and draws nothing for -- advancing the count would put every later material
    // on the wrong index.
    Array arrays;
    int64_t fmt = 0;
    if (!build_surface_arrays(surface, arrays, fmt)) return UINT32_MAX;

    rs->mesh_add_surface_from_arrays(slot->rid, RenderingServer::PRIMITIVE_TRIANGLES, arrays, Array(),
                                     Dictionary(), BitField<RenderingServer::ArrayFormat>(fmt));
    // The index comes from the slot's own count, not from two engine queries: this
    // is the chunk-upload hot path, and `mesh_get_surface_count` before and after
    // every surface is two server calls the old code never made (and can block
    // under a threaded renderer).
    return meshes_[mesh.index].surfaces++;
}

void GodotRenderDevice::set_surface_material(render::MeshHandle mesh, uint32_t surface,
                                             render::MaterialId material) {
    const Slot* slot = find_mesh(mesh);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return;
    if (material == render::kInvalidMaterial || material > materials_.size()) return;
    const RID& material_rid = materials_[material - 1];
    if (!material_rid.is_valid()) return;
    rs->mesh_surface_set_material(slot->rid, static_cast<int32_t>(surface), material_rid);
}

void GodotRenderDevice::set_mesh_bounds(render::MeshHandle mesh, const render::Bounds& bounds) {
    const Slot* slot = find_mesh(mesh);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return;
    rs->mesh_set_custom_aabb(slot->rid, box_from(bounds));
}

uint32_t GodotRenderDevice::surface_count(render::MeshHandle mesh) const {
    const Slot* slot = find_mesh(mesh);
    return slot != nullptr ? slot->surfaces : 0;
}

void GodotRenderDevice::clear_mesh(render::MeshHandle mesh) {
    const Slot* slot = find_mesh(mesh);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return;
    rs->mesh_clear(slot->rid);
    meshes_[mesh.index].surfaces = 0;
}

// ---------------------------------------------------------------------------
// Drawable
// ---------------------------------------------------------------------------
void GodotRenderDevice::set_drawable_mesh(render::DrawableHandle drawable, render::MeshHandle mesh) {
    const Slot* drawable_slot = find_drawable(drawable);
    const Slot* mesh_slot = find_mesh(mesh);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (drawable_slot == nullptr || rs == nullptr) return;
    // Rebinding to an invalid mesh is legal and is the "detach" form: the caller
    // rebinds before destroying, which is what keeps the instance off a base that
    // is about to be freed.
    rs->instance_set_base(drawable_slot->rid, mesh_slot != nullptr ? mesh_slot->rid : RID());
}

void GodotRenderDevice::set_drawable_visible(render::DrawableHandle drawable, bool visible) {
    const Slot* slot = find_drawable(drawable);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return;
    rs->instance_set_visible(slot->rid, visible);
}

void GodotRenderDevice::set_drawable_transform(render::DrawableHandle drawable,
                                               const float transform[16]) {
    const Slot* slot = find_drawable(drawable);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return;
    // Column-major in, Godot's Basis in three columns out: one copy, no transpose.
    godot::Basis basis;
    basis.set_column(0, Vector3(transform[0], transform[1], transform[2]));
    basis.set_column(1, Vector3(transform[4], transform[5], transform[6]));
    basis.set_column(2, Vector3(transform[8], transform[9], transform[10]));
    const Transform3D xform(basis, Vector3(transform[12], transform[13], transform[14]));
    rs->instance_set_transform(slot->rid, xform);
}

void GodotRenderDevice::set_drawable_bounds(render::DrawableHandle drawable,
                                           const render::Bounds& bounds) {
    const Slot* slot = find_drawable(drawable);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return;
    rs->instance_set_custom_aabb(slot->rid, box_from(bounds));
}

void GodotRenderDevice::set_drawable_cast_shadows(render::DrawableHandle drawable, bool cast) {
    const Slot* slot = find_drawable(drawable);
    RenderingServer* rs = RenderingServer::get_singleton();
    if (slot == nullptr || rs == nullptr) return;
    rs->instance_geometry_set_cast_shadows_setting(
        slot->rid, cast ? RenderingServer::SHADOW_CASTING_SETTING_ON
                        : RenderingServer::SHADOW_CASTING_SETTING_OFF);
}

// ---------------------------------------------------------------------------
// Stats
// ---------------------------------------------------------------------------
void GodotRenderDevice::set_timing_enabled(bool enabled) {
    timing_.enabled = enabled;
    // The flag alone is not a switch: the ENGINE has to be told to measure, or the
    // queries below report zero once per frame and look like an idle renderer.
    // The two direct `viewport_set_measure_render_time` calls (the report and the
    // debug screen) are what a device-owned viewport replaces.
    apply_timing_measurement();
}

render::FrameTiming GodotRenderDevice::frame_timing() const {
    render::FrameTiming timing = timing_;
    RenderingServer* rs = RenderingServer::get_singleton();
    // With no viewport there is nothing to measure, and a zero would look like a
    // measurement: the caller gets the struct it set, zeroes and all, and
    // `set_viewport` is how it gets real numbers.
    if (rs == nullptr || !timing.enabled || !viewport_.is_valid()) return timing;
    timing.frame_setup_cpu_ms = rs->get_frame_setup_time_cpu();
    timing.render_cpu_ms = rs->viewport_get_measured_render_time_cpu(viewport_);
    timing.render_gpu_ms = rs->viewport_get_measured_render_time_gpu(viewport_);
    return timing;
}

render::DeviceInfo GodotRenderDevice::device_info() const {
    render::DeviceInfo info;
    const RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return info;
    const godot::String name = rs->get_video_adapter_name();
    const godot::String vendor = rs->get_video_adapter_vendor();
    std::snprintf(info.adapter_name, sizeof(info.adapter_name), "%s", name.utf8().get_data());
    std::snprintf(info.adapter_vendor, sizeof(info.adapter_vendor), "%s", vendor.utf8().get_data());
    return info;
}

// ---------------------------------------------------------------------------
// Bridge and leak check
// ---------------------------------------------------------------------------
RID GodotRenderDevice::mesh_rid(render::MeshHandle mesh) const {
    const Slot* slot = find_mesh(mesh);
    return slot != nullptr ? slot->rid : RID();
}

RID GodotRenderDevice::drawable_rid(render::DrawableHandle drawable) const {
    const Slot* slot = find_drawable(drawable);
    return slot != nullptr ? slot->rid : RID();
}

uint32_t GodotRenderDevice::live_meshes() const {
    uint32_t live = 0;
    for (const Slot& slot : meshes_) {
        if (slot.live) ++live;
    }
    return live;
}

uint32_t GodotRenderDevice::live_drawables() const {
    uint32_t live = 0;
    for (const Slot& slot : drawables_) {
        if (slot.live) ++live;
    }
    return live;
}

render::MaterialId GodotRenderDevice::material_id(const RID& material) {
    check_thread();
    if (!material.is_valid()) return render::kInvalidMaterial;
    // Keyed by the engine's own RID id, so this is a hash lookup rather than a
    // scan. The registry holds two or three materials, which is exactly why a
    // linear scan is the sort of thing that survives review and then gets called
    // once per surface upload; the map costs nothing and removes the question.
    const int64_t key = material.get_id();
    const auto found = material_ids_.find(key);
    if (found != material_ids_.end()) return found->second;
    materials_.push_back(material);
    const render::MaterialId id = static_cast<render::MaterialId>(materials_.size());
    material_ids_.emplace(key, id);
    return id;
}

void GodotRenderDevice::set_viewport(const RID& viewport) {
    viewport_ = viewport;
    // Either order has to end with the engine measuring: a viewport handed over
    // after the flag was set must still switch the measurement on.
    apply_timing_measurement();
}

void GodotRenderDevice::apply_timing_measurement() {
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr || !viewport_.is_valid()) return;
    rs->viewport_set_measure_render_time(viewport_, timing_.enabled);
}

void GodotRenderDevice::check_thread() const {
    // Debug builds only: a release build should not pay for a thread id compare
    // per call, and NDEBUG turns this into nothing.
    assert(std::this_thread::get_id() == frame_thread_ &&
           "the render device is frame-thread only: resolve the RID on the frame thread "
           "before dispatching, or move the call to the frame thread");
}

const GodotRenderDevice::Slot* GodotRenderDevice::find_mesh(render::MeshHandle mesh) const {
    check_thread();
    if (!mesh.is_valid() || mesh.index >= meshes_.size()) return nullptr;
    const Slot& slot = meshes_[mesh.index];
    if (!slot.live || slot.generation != mesh.generation) return nullptr;
    return &slot;
}

const GodotRenderDevice::Slot* GodotRenderDevice::find_drawable(render::DrawableHandle drawable) const {
    check_thread();
    if (!drawable.is_valid() || drawable.index >= drawables_.size()) return nullptr;
    const Slot& slot = drawables_[drawable.index];
    if (!slot.live || slot.generation != drawable.generation) return nullptr;
    return &slot;
}

} // namespace VoxelEngine
