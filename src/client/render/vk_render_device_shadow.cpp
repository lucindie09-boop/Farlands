#include "src/client/render/vk_render_device.hpp"

#include "src/client/render/vk_pipeline.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace vk1 {

void VulkanRenderDevice::draw_shadow(VkCommandBuffer cmd, VkPipelineLayout layout,
                                     IndirectParams& params, const float light_matrix[16]) {
    if (textures_ == nullptr) {
        return;
    }
    std::vector<VkBuffer> buffers;
    buffers.reserve(slabs_.size());
    for (const Slab& slab : slabs_) {
        buffers.push_back(slab.buffer);
    }
    const uint32_t slabs = std::min<uint32_t>(static_cast<uint32_t>(buffers.size()),
                                              params.slab_capacity());
    params.sync_slabs(buffers.data(), slabs);

    const float* m = light_matrix;
    // One block in clip x or y: the length of the matrix's x row.
    const float per_block = std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]);
    uint8_t* entries = params.params(0);
    VkDrawIndirectCommand* commands = params.commands(0);
    uint32_t count = 0;
    for (const DrawableSlot& drawable : drawables_) {
        if (!drawable.live || !drawable.visible) {
            continue;
        }
        const MeshSlot* mesh = find_mesh(drawable.mesh);
        if (mesh == nullptr) {
            continue;
        }
        // Skip what cannot land in the map. Anything unbounded is drawn.
        if (drawable.is_translation && (drawable.has_bounds || mesh->has_bounds)) {
            const render::Bounds& box = drawable.has_bounds ? drawable.bounds : mesh->bounds;
            const float x = box.center[0] + drawable.origin[0];
            const float y = box.center[1] + drawable.origin[1];
            const float z = box.center[2] + drawable.origin[2];
            const float radius = (box.half_extents[0] + box.half_extents[1]
                                  + box.half_extents[2]) * per_block;
            const float cx = m[0] * x + m[4] * y + m[8] * z + m[12];
            const float cy = m[1] * x + m[5] * y + m[9] * z + m[13];
            if (std::fabs(cx) > 1.0f + radius || std::fabs(cy) > 1.0f + radius) {
                continue;
            }
        }
        for (const Surface& surface : mesh->surfaces) {
            if (surface.material == water_material_ || surface.slab >= slabs) {
                continue;
            }
            if (count >= IndirectParams::kParamCapacity) {
                break;
            }
            // The same 64-byte entry `indirect_append` writes; the shader resolves
            // indices itself, so no index buffer is bound and pad stays zero.
            uint8_t* entry = entries + static_cast<size_t>(count) * IndirectParams::kParamBytes;
            std::memset(entry, 0, IndirectParams::kParamBytes);
            std::memcpy(entry, drawable.origin, sizeof(drawable.origin));
            auto* stream = reinterpret_cast<uint32_t*>(entry + 16);
            for (uint32_t i = 0; i < render::kChunkStreamCount; ++i) {
                stream[i] = static_cast<uint32_t>(surface.stream_offsets[i] / 4);
            }
            auto* index = reinterpret_cast<uint32_t*>(entry + 32);
            index[0] = surface.slab;
            if (surface.indexed) {
                index[1] = static_cast<uint32_t>(surface.index_offset / 4);
                index[2] = surface.index_type == VK_INDEX_TYPE_UINT16 ? 2u : 4u;
            }
            commands[count] = {surface.indexed ? surface.index_count : surface.vertex_count,
                               1, 0, count};
            ++count;
        }
    }
    if (count == 0) {
        return;
    }
    vmaFlushAllocation(context_->allocator(), params.allocation(), 0, VK_WHOLE_SIZE);
    const VkDescriptorSet textures = textures_->descriptor_set();
    const VkDescriptorSet draws = params.params_set(0);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &textures, 0,
                            nullptr);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 2, 1, &draws, 0,
                            nullptr);
    vkCmdDrawIndirect(cmd, params.buffer(), params.command_offset(0), count,
                      sizeof(VkDrawIndirectCommand));
}

} // namespace vk1
