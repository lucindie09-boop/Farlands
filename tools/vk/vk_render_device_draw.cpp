// The draw half of the Vulkan render device: `flush()`, which is one vkCmdDrawIndexed
// per surface of every visible drawable.
//
// Nothing here culls, sorts or batches: the interface has no view object yet (see
// render/render_device.hpp -- a batch visibility call and a view are what occlusion
// culling needs, and they are added when that work starts), and V1 draws a fixed
// neighbourhood. What this file DOES have to get right is the frozen half of the
// contract: the push constant is the drawable's model-view-projection as one
// column-major mat4, and the pipeline's four vertex bindings are the surface's four
// stream offsets.

#include "tools/vk/vk_render_device.hpp"

#include "tools/vk/vk_pipeline.hpp"

namespace vk1 {
namespace {

// out = a * b, all column-major: out[column * 4 + row]. Vendored here rather than
// included because the tree has no matrix type an engine-free tool may use and this
// is the only multiplication V1 needs -- the camera's projection and view arrive
// already multiplied by the scene driver.
void multiply(const float a[16], const float b[16], float out[16]) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[k * 4 + row] * b[column * 4 + k];
            }
            out[column * 4 + row] = sum;
        }
    }
}

} // namespace

void VulkanRenderDevice::flush() {
    if (!frame_open_ || frame_.cmd == VK_NULL_HANDLE) {
        return;
    }
    const VkCommandBuffer cmd = frame_.cmd;
    const bool any = [this]() {
        for (const DrawableSlot& drawable : drawables_) {
            if (drawable.live && drawable.visible && drawable.mesh.is_valid()) {
                return true;
            }
        }
        return false;
    }();
    if (!any) {
        return;  // an empty frame still presents; it just records nothing
    }

    pipeline_->bind(cmd);
    // The one texture array the pipeline's set 0 was built for. Bound once per
    // frame because V1 has one material: `set_surface_material` is accepted and
    // ignored (see vk_render_device.cpp), and a second material would be a second
    // descriptor set rather than a different call here.
    const VkDescriptorSet textures = textures_->descriptor_set();
    if (textures != VK_NULL_HANDLE) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_->layout(), 0, 1,
                                &textures, 0, nullptr);
    }

    for (const DrawableSlot& drawable : drawables_) {
        if (!drawable.live || !drawable.visible || !drawable.mesh.is_valid()) {
            continue;
        }
        const MeshSlot* mesh = find_mesh(drawable.mesh);
        if (mesh == nullptr || mesh->surfaces.empty()) {
            continue;
        }
        record_drawable(cmd, drawable, *mesh);
    }
}

void VulkanRenderDevice::record_drawable(VkCommandBuffer cmd, const DrawableSlot& drawable,
                                         const MeshSlot& mesh) {
    float model_view_projection[16];
    multiply(view_projection_, drawable.transform, model_view_projection);
    // The push-constant block the pipeline layout and the vertex shader both
    // declare: `layout(push_constant) uniform Push { mat4 model_view_projection; }`.
    vkCmdPushConstants(cmd, pipeline_->layout(), VK_SHADER_STAGE_VERTEX_BIT, 0,
                       static_cast<uint32_t>(sizeof(model_view_projection)),
                       model_view_projection);

    for (const Surface& surface : mesh.surfaces) {
        // Four bindings into one buffer: the streams were packed into it in order
        // (position, light, material, uv) by the upload, which is why the offsets
        // are stored rather than recomputed here.
        VkBuffer buffers[render::kChunkStreamCount];
        VkDeviceSize offsets[render::kChunkStreamCount];
        for (uint32_t i = 0; i < render::kChunkStreamCount; ++i) {
            buffers[i] = surface.buffer;
            offsets[i] = surface.stream_offsets[i];
        }
        vkCmdBindVertexBuffers(cmd, 0, render::kChunkStreamCount, buffers, offsets);
        if (surface.indexed) {
            vkCmdBindIndexBuffer(cmd, surface.buffer, surface.index_offset, surface.index_type);
            vkCmdDrawIndexed(cmd, surface.index_count, 1, 0, 0, 0);
        } else {
            // The interface allows a non-indexed surface (nothing in this tree
            // builds one), and refusing it at the draw would be worse than
            // drawing it: the vertices are already there in stream order.
            vkCmdDraw(cmd, surface.vertex_count, 1, 0, 0);
        }
        ++drawn_surfaces_;
    }
}

} // namespace vk1
