// The Vulkan `render::RenderDevice`: handles, the frame's camera, and the two
// tables a drawable is looked up in. The upload half is
// vk_render_device_upload.cpp and the draw half vk_render_device_draw.cpp.
//
// The handles are the interface's own (index + generation, index 0 never live), so
// a stale copy of a destroyed handle is harmless here for the same reason it is in
// the Godot backend: the generation is compared before the slot is touched.
//
// Everything in this file is frame-thread only, like every other implementation of
// the interface: the tables are plain vectors and a worker would race the
// push_back that grows them.

#include "src/client/render/vk_render_device.hpp"

#include "src/client/render/vk_pipeline.hpp"
// The water pipeline is only ever held by pointer here, but `sync_scene_pass`
// calls into it, so this file needs its definition as well as the declaration.
#include "src/client/render/vk_water.hpp"
// hiz_->record / frame_draws dereference the pointer, so the definition is
// needed here, not just the forward declaration in the header.
#include "src/client/render/vk_hiz.hpp"

#include <cstdio>
#include <utility>

namespace vk1 {

VulkanRenderDevice::VulkanRenderDevice(Context& context, ChunkPipeline& pipeline,
                                       TextureArray& textures)
    : context_(&context), pipeline_(&pipeline), textures_(&textures) {}

void VulkanRenderDevice::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    // The two pipelines a flush can bind, in the order a frame meets them. Each keeps its own
    // stamp and rebuilds only when the pass really moved, so this is two comparisons a frame
    // in the ordinary case.
    if (pipeline_ != nullptr) pipeline_->sync_scene_pass(pass, generation);
    if (water_pipeline_ != nullptr) water_pipeline_->sync_scene_pass(pass, generation);
}

void VulkanRenderDevice::set_water_pipeline(WaterPipeline* water_pipeline) {
    water_pipeline_ = water_pipeline;
    // Its own key, a function-local static, so the id is stable for the life of the
    // process, which is what makes a second call a lookup rather than a second registration.
    static const int kWaterMaterialKey = 0;
    water_material_ = water_pipeline != nullptr ? register_material(&kWaterMaterialKey)
                                                : render::kInvalidMaterial;
}

VkDescriptorSetLayout VulkanRenderDevice::texture_layout() const {
    return textures_ != nullptr ? textures_->descriptor_set_layout() : VK_NULL_HANDLE;
}

VulkanRenderDevice::~VulkanRenderDevice() {
    // Destroying the device with handles still live is a caller bug, and it is
    // exactly the leak the shutdown log is supposed to name, so say so rather than
    // exit quietly. The buffers are still freed below: the context is destroyed
    // after this object by the driver.
    uint32_t live_meshes = 0;
    uint32_t live_drawables = 0;
    for (MeshSlot& slot : meshes_) {
        if (slot.live) {
            ++live_meshes;
            release_surfaces(slot);
            slot.live = false;
        }
    }
    for (DrawableSlot& slot : drawables_) {
        if (slot.live) {
            ++live_drawables;
            slot.live = false;
        }
    }
    if (live_meshes != 0 || live_drawables != 0) {
        std::fprintf(stderr,
                     "vulkan_v1: device destroyed with %u live meshes and %u live drawables\n",
                     live_meshes, live_drawables);
    }
    // Nothing may outlive the device: a batch that never landed still owns a fence, a
    // command pool and a staging buffer, and the context is destroyed after this object.
    context_->wait_frame();
    reap_uploads(true);
    destroy_upload_objects();
    destroy_slabs();
    destroy_blocks();
}

bool VulkanRenderDevice::no_live_handles() const {
    for (const MeshSlot& slot : meshes_) {
        if (slot.live) return false;
    }
    for (const DrawableSlot& slot : drawables_) {
        if (slot.live) return false;
    }
    return true;
}

void VulkanRenderDevice::begin_frame(const FrameTarget& target) {
    // Context::begin_frame has just waited THIS slot's fence, which covers the frame
    // two submissions back. release_retired_ranges frees only that slot's retired
    // list: every submission that could name those ranges is complete, while the
    // other slot's in-flight frame may still be reading its own.
    release_retired_ranges();
    frame_ = target;
    frame_open_ = true;
    drawn_surfaces_ = 0;
}

void VulkanRenderDevice::set_view_projection(const float view_projection[16]) {
    for (int i = 0; i < 16; ++i) {
        view_projection_[i] = view_projection[i];
    }
    // The culling planes come from the same matrix the frame draws with, at the same
    // moment it is installed: two cameras would make the cull test disagree with the
    // picture, and the disagreement shows up as chunks missing at the screen edge.
    frustum::extract(view_projection_, cull_planes_);
    cull_planes_valid_ = true;
}

// ---------------------------------------------------------------------------
// Handles
// ---------------------------------------------------------------------------
render::MeshHandle VulkanRenderDevice::create_mesh() {
    for (size_t i = 0; i < meshes_.size(); ++i) {
        MeshSlot& slot = meshes_[i];
        if (!slot.live) {
            slot.live = true;
            slot.surfaces.clear();
            return render::MeshHandle{static_cast<uint32_t>(i + 1), slot.generation};
        }
    }
    MeshSlot slot;
    slot.live = true;
    meshes_.push_back(std::move(slot));
    const MeshSlot& added = meshes_.back();
    return render::MeshHandle{static_cast<uint32_t>(meshes_.size()), added.generation};
}

// cull_order_ membership: a slot is walked only while it is live, visible and
// bound to a valid mesh -- the same triple the walk's first check tested, kept
// current here so the walk scans ~4K indices instead of ~13K slots. Clearing
// is a tombstone (the slot.hot flag drops, the index stays until compaction).
void VulkanRenderDevice::refresh_hot(uint32_t index) {
    DrawableSlot& slot = drawables_[index];
    const bool hot = slot.live && slot.visible && slot.mesh.is_valid();
    if (hot == slot.hot) {
        return;
    }
    slot.hot = hot;
    cull_hot_dirty_ = true;  // cull_order_ changed: the parallel CullHot array must rebuild
    if (hot && slot.listed) {
        --cull_tombstones_;  // revive the entry already there
    } else if (hot) {
        slot.listed = true;
        cull_order_.push_back(index);
    } else {
        ++cull_tombstones_;
    }
}

// Rebuilds cull_hot_ from cull_order_ after any mutation that could change a
// record's fields: the walk's culled fast path reads only CullHot, so a stale
// box, pass count or water flag would cull or skip wrongly. Runs once per
// dirty flush, not per mutation -- streaming frames pay it every frame, a
// settled scene never does.
void VulkanRenderDevice::rebuild_cull_hot() {
    cull_hot_.resize(cull_order_.size());
    for (size_t j = 0; j < cull_order_.size(); ++j) {
        const DrawableSlot& slot = drawables_[cull_order_[j]];
        const MeshSlot* mesh = find_mesh(slot.mesh);
        CullHot& hot = cull_hot_[j];
        hot.pass0 = 0;
        hot.flags = CullHot::kSkip;
        // Tombstoned order entries (a cleared slot.hot awaiting compaction)
        // must not leak into the walk: an invisible drawable's stale record
        // would still count surfaces and could push a water entry.
        if (!slot.live || !slot.visible || !slot.mesh.is_valid()
            || mesh == nullptr || mesh->surfaces.empty()) {
            continue;
        }
        hot.flags = 0;
        hot.pass0 = mesh->pass_surfaces[0];
        if (mesh->pass_surfaces[1] != 0) {
            hot.flags |= CullHot::kWater;
        }
        const bool seam_box = slot.has_bounds;
        if (seam_box || mesh->has_bounds) {
            const render::Bounds& box = seam_box ? slot.bounds : mesh->bounds;
            for (int axis = 0; axis < 3; ++axis) {
                hot.center[axis] = box.center[axis] + slot.origin[axis];
                hot.half[axis] = box.half_extents[axis];
            }
            hot.flags |= CullHot::kBox;
        }
    }
    cull_hot_dirty_ = false;
}

render::DrawableHandle VulkanRenderDevice::create_drawable() {
    for (size_t i = 0; i < drawables_.size(); ++i) {
        DrawableSlot& slot = drawables_[i];
        if (!slot.live) {
            slot.live = true;
            slot.visible = true;
            slot.mesh = render::MeshHandle{};
            refresh_hot(static_cast<uint32_t>(i));
            return render::DrawableHandle{static_cast<uint32_t>(i + 1), slot.generation};
        }
    }
    DrawableSlot slot;
    slot.live = true;
    drawables_.push_back(std::move(slot));
    const DrawableSlot& added = drawables_.back();
    return render::DrawableHandle{static_cast<uint32_t>(drawables_.size()), added.generation};
}

void VulkanRenderDevice::destroy_mesh(render::MeshHandle mesh) {
    MeshSlot* slot = find_mesh(mesh);
    if (slot == nullptr) {
        return;  // already destroyed, or a stale generation: dropping it is right
    }
    release_surfaces(*slot);
    slot->live = false;
    ++slot->generation;  // a copy of the old handle stops resolving here
    cull_hot_dirty_ = true;
}

void VulkanRenderDevice::destroy_drawable(render::DrawableHandle drawable) {
    DrawableSlot* slot = find_drawable(drawable);
    if (slot == nullptr) {
        return;
    }
    slot->live = false;
    slot->mesh = render::MeshHandle{};
    ++slot->generation;
    refresh_hot(static_cast<uint32_t>(drawable.index - 1));
}

render::MaterialId VulkanRenderDevice::register_material(const void* backend_material) {
    if (backend_material == nullptr) {
        return render::kInvalidMaterial;
    }
    for (size_t i = 0; i < materials_.size(); ++i) {
        if (materials_[i] == backend_material) {
            return static_cast<render::MaterialId>(i + 1);
        }
    }
    materials_.push_back(backend_material);
    return static_cast<render::MaterialId>(materials_.size());
}

void VulkanRenderDevice::set_surface_material(render::MeshHandle mesh, uint32_t surface,
                                              render::MaterialId material) {
    // Stored, and it now picks a pipeline: V1 has two of them (the chunk one and the
    // far field's), and the id is how a recorded surface says which. It used to be
    // accepted and ignored, which was true while there was one pipeline to draw with.
    // Every id but the far field's records with the chunk pipeline, including the
    // invalid one, so a call site that never sets a material keeps what it had.
    MeshSlot* slot = find_mesh(mesh);
    if (slot == nullptr || surface >= slot->surfaces.size()) {
        return;
    }
    Surface& target = slot->surfaces[surface];
    const auto pass_of = [this](const Surface& s) {
        return water_pipeline_ != nullptr && s.material == water_material_ ? 1u : 0u;
    };
    const uint32_t was = pass_of(target);
    target.material = material;
    const uint32_t now = pass_of(target);
    if (was != now) {
        --slot->pass_surfaces[was];
        ++slot->pass_surfaces[now];
        cull_hot_dirty_ = true;  // the pass split a CullHot record caches
    }
}

void VulkanRenderDevice::set_mesh_bounds(render::MeshHandle mesh, const render::Bounds& bounds) {
    // A mesh drawn from one instance per chunk is culled per chunk, so the box is the
    // mesh's own and the drawable's transform places it. It is captured once, when the
    // mesh is created, because a chunk's box never changes while the handle lives --
    // the mesh manager clears the surfaces and refills them, not the box. A mesh with
    // no box is drawn unconditionally rather than guessed at.
    MeshSlot* slot = find_mesh(mesh);
    if (slot == nullptr) {
        return;
    }
    slot->bounds = bounds;
    slot->has_bounds = true;
    cull_hot_dirty_ = true;
}

uint32_t VulkanRenderDevice::surface_count(render::MeshHandle mesh) const {
    const MeshSlot* slot = find_mesh(mesh);
    return slot == nullptr ? 0u : static_cast<uint32_t>(slot->surfaces.size());
}

void VulkanRenderDevice::clear_mesh(render::MeshHandle mesh) {
    MeshSlot* slot = find_mesh(mesh);
    if (slot == nullptr) {
        return;
    }
    release_surfaces(*slot);
    cull_hot_dirty_ = true;
}

void VulkanRenderDevice::set_drawable_mesh(render::DrawableHandle drawable,
                                           render::MeshHandle mesh) {
    DrawableSlot* slot = find_drawable(drawable);
    if (slot == nullptr) {
        return;
    }
    // An invalid mesh is the detach form, and it is what "rebind before destroy"
    // means: the drawable stops referring to the mesh before the mesh is freed.
    slot->mesh = mesh;
    cull_hot_dirty_ = true;  // a same-hot mesh swap still changes every cached field
    refresh_hot(static_cast<uint32_t>(drawable.index - 1));
}

void VulkanRenderDevice::set_drawable_visible(render::DrawableHandle drawable, bool visible) {
    DrawableSlot* slot = find_drawable(drawable);
    if (slot != nullptr) {
        slot->visible = visible;
        refresh_hot(static_cast<uint32_t>(drawable.index - 1));
    }
}

void VulkanRenderDevice::set_eye_position(float x, float y, float z) {
    eye_[0] = x;
    eye_[1] = y;
    eye_[2] = z;
    eye_known_ = true;
}

void VulkanRenderDevice::set_drawable_transform(render::DrawableHandle drawable,
                                                const float transform[16]) {
    DrawableSlot* slot = find_drawable(drawable);
    if (slot == nullptr) {
        return;
    }
    slot->origin[0] = transform[12];
    slot->origin[1] = transform[13];
    slot->origin[2] = transform[14];
    // The Hi-Z bucket bounds are only valid under a pure translation: identity
    // basis, zero perspective row, w = 1; translation free. Decided once here
    // rather than per drawable per frame in the walk.
    slot->is_translation =
        transform[15] == 1.0f && transform[0] == 1.0f
        && transform[5] == 1.0f && transform[10] == 1.0f
        && transform[1] == 0.0f && transform[2] == 0.0f
        && transform[3] == 0.0f && transform[4] == 0.0f
        && transform[6] == 0.0f && transform[7] == 0.0f
        && transform[8] == 0.0f && transform[9] == 0.0f
        && transform[11] == 0.0f;
    cull_hot_dirty_ = true;  // the hot record's world box moved with the origin
}

void VulkanRenderDevice::set_drawable_bounds(render::DrawableHandle drawable,
                                             const render::Bounds& bounds) {
    // The per-instance box, grown by whichever world effect moves the geometry. V1's chunk
    // and water shaders both run `bend_world` (`src/client/render/shaders/environment.glslinc`), so
    // this is the box the cull test has to use: the mesh's own box describes where the
    // world is BEFORE the shader curves it, and a chunk the bend pulls into view would be
    // culled while it is on screen. The mesh's space, like `set_mesh_bounds`, so the draw
    // path places it by the drawable's transform.
    DrawableSlot* slot = find_drawable(drawable);
    if (slot == nullptr) {
        return;
    }
    slot->bounds = bounds;
    slot->has_bounds = true;
    cull_hot_dirty_ = true;
}

void VulkanRenderDevice::set_drawable_cast_shadows(render::DrawableHandle drawable, bool cast) {
    // V1 has no shadow pass at all, and every call site in the tree turns casting
    // off, which is why the interface makes it one bool rather than an engine enum.
    // Recorded nowhere on purpose: a flag nothing reads is worse than a comment.
    (void)drawable;
    (void)cast;
}

// ---------------------------------------------------------------------------
// Lookup
// ---------------------------------------------------------------------------
VulkanRenderDevice::MeshSlot* VulkanRenderDevice::find_mesh(render::MeshHandle handle) {
    if (!handle.is_valid() || handle.index > meshes_.size()) {
        return nullptr;
    }
    MeshSlot& slot = meshes_[handle.index - 1];
    return (slot.live && slot.generation == handle.generation) ? &slot : nullptr;
}

const VulkanRenderDevice::MeshSlot* VulkanRenderDevice::find_mesh(render::MeshHandle handle) const {
    if (!handle.is_valid() || handle.index > meshes_.size()) {
        return nullptr;
    }
    const MeshSlot& slot = meshes_[handle.index - 1];
    return (slot.live && slot.generation == handle.generation) ? &slot : nullptr;
}

VulkanRenderDevice::DrawableSlot* VulkanRenderDevice::find_drawable(
    render::DrawableHandle handle) {
    if (!handle.is_valid() || handle.index > drawables_.size()) {
        return nullptr;
    }
    DrawableSlot& slot = drawables_[handle.index - 1];
    return (slot.live && slot.generation == handle.generation) ? &slot : nullptr;
}

void VulkanRenderDevice::release_surfaces(MeshSlot& slot) {
    for (Surface& surface : slot.surfaces) {
        destroy_surface(surface);
    }
    slot.surfaces.clear();
    slot.pass_surfaces[0] = 0;
    slot.pass_surfaces[1] = 0;
    // The per-bucket Hi-Z table is derived from the surfaces just released;
    // the next add_surface set rebuilds it. `bounds`/`has_bounds` deliberately
    // survive -- the seam sets the box once per mesh, not per surface.
    slot.bucket_mask = 0;
    slot.has_unbucketed = false;
}

void VulkanRenderDevice::record_hiz(VkCommandBuffer cmd) {
    // Same gate the draw walk used to build the list: an uncalled frame
    // (`--shot-alt`'s second pass) records nothing, and the verdicts the last
    // real frame wrote stay the ones the walk reads.
    if (hiz_ == nullptr || !hiz_occlusion_ || !culling_enabled_ || !eye_known_) {
        return;
    }
    hiz_->record(*context_, cmd, view_projection_, eye_);
}

uint32_t VulkanRenderDevice::hiz_frame_entries() const {
    return hiz_ != nullptr ? hiz_->frame_draws() : 0;
}

} // namespace vk1
