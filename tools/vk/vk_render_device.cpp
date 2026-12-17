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

#include "tools/vk/vk_render_device.hpp"

#include "tools/vk/vk_pipeline.hpp"
// The water and far-field pipelines are only ever held by pointer here, but `sync_scene_pass`
// calls into them, so this file needs their definitions as well as the declarations.
#include "tools/vk/vk_water.hpp"

#include <cstdio>
#include <utility>

namespace vk1 {

VulkanRenderDevice::VulkanRenderDevice(Context& context, ChunkPipeline& pipeline,
                                       TextureArray& textures,
                                       LodPipeline* lod_pipeline)
    : context_(&context), pipeline_(&pipeline), textures_(&textures) {
    set_lod_pipeline(lod_pipeline);
}

void VulkanRenderDevice::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    // The three pipelines a flush can bind, in the order a frame meets them. Each keeps its own
    // stamp and rebuilds only when the pass really moved, so this is three comparisons a frame
    // in the ordinary case.
    if (pipeline_ != nullptr) pipeline_->sync_scene_pass(pass, generation);
    if (water_pipeline_ != nullptr) water_pipeline_->sync_scene_pass(pass, generation);
    if (lod_pipeline_ != nullptr) lod_pipeline_->sync_scene_pass(pass, generation);
}

void VulkanRenderDevice::set_lod_pipeline(LodPipeline* lod_pipeline) {
    lod_pipeline_ = lod_pipeline;
    // The far field's material is registered ONCE, here, and its id is what the
    // presenter hands the grid: a surface wearing it is recorded with the far field's
    // pipeline, every other surface with the chunk one. The key is a function-local
    // static so its address is stable for the life of the process, which is what makes
    // a second call a lookup rather than a second registration.
    static const int kFarFieldMaterialKey = 0;
    lod_material_ = lod_pipeline != nullptr ? register_material(&kFarFieldMaterialKey)
                                            : render::kInvalidMaterial;
}

void VulkanRenderDevice::set_water_pipeline(WaterPipeline* water_pipeline) {
    water_pipeline_ = water_pipeline;
    // Its own key, a distinct function-local static, so the id cannot collide with the
    // far field's -- the two would otherwise share one registered material and the draw
    // could not tell them apart.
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
    for (const RetiredBuffer& retired : retired_buffers_) {
        vmaDestroyBuffer(context_->allocator(), retired.buffer, retired.allocation);
    }
    retired_buffers_.clear();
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
    // Context::begin_frame has just waited the previous frame's fence, so every buffer
    // retired before this point is no longer named by a submitted command buffer.
    for (const RetiredBuffer& retired : retired_buffers_) {
        vmaDestroyBuffer(context_->allocator(), retired.buffer, retired.allocation);
    }
    retired_buffers_.clear();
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

render::DrawableHandle VulkanRenderDevice::create_drawable() {
    for (size_t i = 0; i < drawables_.size(); ++i) {
        DrawableSlot& slot = drawables_[i];
        if (!slot.live) {
            slot.live = true;
            slot.visible = true;
            slot.mesh = render::MeshHandle{};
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
}

void VulkanRenderDevice::destroy_drawable(render::DrawableHandle drawable) {
    DrawableSlot* slot = find_drawable(drawable);
    if (slot == nullptr) {
        return;
    }
    slot->live = false;
    slot->mesh = render::MeshHandle{};
    ++slot->generation;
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
    slot->surfaces[surface].material = material;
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
}

void VulkanRenderDevice::set_drawable_visible(render::DrawableHandle drawable, bool visible) {
    DrawableSlot* slot = find_drawable(drawable);
    if (slot != nullptr) {
        slot->visible = visible;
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
    for (int i = 0; i < 16; ++i) {
        slot->transform[i] = transform[i];
    }
}

void VulkanRenderDevice::set_drawable_bounds(render::DrawableHandle drawable,
                                             const render::Bounds& bounds) {
    // The per-instance box, grown by whichever world effect moves the geometry. V1's chunk
    // and water shaders both run `bend_world` (`tools/vk/shaders/environment.glslinc`), so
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
}

} // namespace vk1
