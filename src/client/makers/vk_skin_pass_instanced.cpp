// The skin pass's instanced path: a mob body is one rest mesh a model and a pose a frame.
//
// See vk_skin_pass.hpp. Split from vk_skin_pass.cpp at the line cap along the responsibility the
// split follows: that file owns the streamed triangles the player, the held things and the drops
// use; this one owns the crowd, whose mesh never changes and whose only per-frame data is a part
// matrix a part and one cell light a body.

#include "src/client/makers/vk_skin_pass.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/makers/vk_skin_pass_internal.hpp"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {

int32_t SkinPass::register_mob_mesh(const std::vector<detail::MobVertex>& vertices) {
    if (context_ == nullptr || instanced_pipeline_ == VK_NULL_HANDLE || vertices.empty()) {
        return -1;
    }
    MobMesh mesh;
    mesh.vertices = static_cast<uint32_t>(vertices.size());
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(vertices.size() * sizeof(detail::MobVertex));
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = bytes;
    info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context_->allocator(), &info, &allocation_info, &mesh.buffer,
                        &mesh.allocation, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "skin pass: a mob mesh did not allocate\n");
        return -1;
    }
    void* mapped = nullptr;
    if (vmaMapMemory(context_->allocator(), mesh.allocation, &mapped) != VK_SUCCESS) {
        vmaDestroyBuffer(context_->allocator(), mesh.buffer, mesh.allocation);
        return -1;
    }
    std::memcpy(mapped, vertices.data(), static_cast<size_t>(bytes));
    vmaFlushAllocation(context_->allocator(), mesh.allocation, 0, VK_WHOLE_SIZE);
    vmaUnmapMemory(context_->allocator(), mesh.allocation);
    mob_meshes_.push_back(mesh);
    instances_.emplace_back();
    return static_cast<int32_t>(mob_meshes_.size() - 1);
}

void SkinPass::add_mob_instance(int32_t mesh, const float* rows, int32_t part_count,
                                const float light[4], int32_t layer, float flash) {
    if (mesh < 0 || static_cast<size_t>(mesh) >= mob_meshes_.size()) return;
    if (instances_.size() < mob_meshes_.size()) instances_.resize(mob_meshes_.size());
    MobInstance instance{};
    const int32_t parts = part_count < detail::kMobMaxParts ? part_count : detail::kMobMaxParts;
    for (int32_t p = 0; p < parts; ++p) {
        for (int32_t i = 0; i < 12; ++i) {
            instance.parts[p][i] = rows[p * 12 + i];
        }
    }
    for (int32_t i = 0; i < 4; ++i) instance.light[i] = light[i];
    instance.layer = static_cast<float>(layer);
    instance.flash = flash < 0.0f ? 0.0f : (flash > 1.0f ? 1.0f : flash);
    instances_[static_cast<size_t>(mesh)].push_back(instance);
}

bool SkinPass::ensure_instance_capacity(uint32_t slot, VkDeviceSize bytes) {
    if (context_ == nullptr) return false;
    if (instance_buffer_[slot] != VK_NULL_HANDLE && instance_capacity_[slot] >= bytes) {
        return true;
    }
    if (instance_buffer_[slot] != VK_NULL_HANDLE) {
        // NOT freed here: the previous frame's submission may still be reading it, and freeing a
        // buffer the GPU is using is the kind of fault that only shows up on someone else's
        // driver. Only this slot's old buffer is retired; it is freed at `destroy_instanced`,
        // which only runs when the pass is torn down. Growth is rare (the first allocation
        // already covers a crowd of kMobInstanceSlack bodies) so the retained memory stays small.
        retired_instances_.emplace_back(instance_buffer_[slot], instance_allocation_[slot]);
        instance_buffer_[slot] = VK_NULL_HANDLE;
        instance_allocation_[slot] = VK_NULL_HANDLE;
        instance_capacity_[slot] = 0;
        instance_mapped_[slot] = nullptr;
    }
    // A crowd's minimum up front: the spawn rules top out in the low hundreds, so sizing for
    // thousands on the first call means a body appearing mid-run never reallocates at all.
    const VkDeviceSize minimum =
        static_cast<VkDeviceSize>(detail::kMobInstanceSlack) * sizeof(MobInstance);
    const VkDeviceSize wanted = bytes > minimum ? bytes : minimum;
    const VkDeviceSize size = (wanted + 4095) & ~VkDeviceSize(4095);
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    // Mapped once for the run (see `draw_instances`), which writes a merged instance array into
    // it and flushes only the written range.
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                            VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo created{};
    if (vmaCreateBuffer(context_->allocator(), &info, &allocation_info,
                        &instance_buffer_[slot], &instance_allocation_[slot],
                        &created) != VK_SUCCESS) {
        instance_buffer_[slot] = VK_NULL_HANDLE;
        instance_allocation_[slot] = VK_NULL_HANDLE;
        instance_capacity_[slot] = 0;
        return false;
    }
    instance_mapped_[slot] = created.pMappedData;
    instance_capacity_[slot] = size;
    // The slot's set names the buffer, so a reallocation has to rewrite the binding: an old
    // handle here samples freed memory, the same trap `begin()`'s texture rewrite exists for.
    VkDescriptorBufferInfo buffer_info{};
    buffer_info.buffer = instance_buffer_[slot];
    buffer_info.offset = 0;
    buffer_info.range = VK_WHOLE_SIZE;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set_[slot];
    write.dstBinding = 2;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &buffer_info;
    vkUpdateDescriptorSets(context_->device(), 1, &write, 0, nullptr);
    return true;
}

bool SkinPass::build_instanced_pipeline(VkRenderPass pass) {
    if (context_ == nullptr) return false;
    const VkDevice device = context_->device();
    const VkShaderModule vert = detail::load_shader(
        device, std::string(shader_dir_) + "/skin_instanced.vert.spv");
    const VkShaderModule frag =
        detail::load_shader(device, std::string(shader_dir_) + "/skin.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(detail::MobVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[7]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(detail::MobVertex, x)};
    attributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(detail::MobVertex, u)};
    attributes[2] = {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(detail::MobVertex, nx)};
    attributes[3] = {3, 0, VK_FORMAT_R32_SFLOAT, offsetof(detail::MobVertex, tint)};
    attributes[4] = {4, 0, VK_FORMAT_R32_SFLOAT, offsetof(detail::MobVertex, part)};
    attributes[5] = {5, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(detail::MobVertex, r)};
    attributes[6] = {6, 0, VK_FORMAT_R32_SFLOAT, offsetof(detail::MobVertex, source)};
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 7;
    vertex_input.pVertexAttributeDescriptions = attributes;

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName = "main";

    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = context_->sample_count_flag();
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blend_attachment{};
    blend_attachment.blendEnable = VK_FALSE;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_attachment;
    const VkDynamicState dynamic_states[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamic_states;
    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertex_input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = layout_;
    info.renderPass = pass;
    info.subpass = 0;
    const VkResult result = vkCreateGraphicsPipelines(
        device, context_->pipeline_cache(), 1, &info, nullptr, &instanced_pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "skin pass: the instanced pipeline failed (%d)\n",
                     static_cast<int>(result));
        instanced_pipeline_ = VK_NULL_HANDLE;
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

void SkinPass::draw_instances(VkCommandBuffer cmd) {
    if (instanced_pipeline_ == VK_NULL_HANDLE) return;
    size_t total = 0;
    for (const std::vector<MobInstance>& list : instances_) total += list.size();
    if (total == 0) return;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(total * sizeof(MobInstance));
    const uint32_t slot = context_->frame_slot();
    if (!ensure_instance_capacity(slot, bytes)) return;
    // Written straight into the buffer that stays mapped (`ensure_instance_capacity`), and only
    // the written range is flushed: the whole-buffer flush this used to do invalidated every
    // instance ever staged, every frame.
    void* mapped = instance_mapped_[slot];
    bool unmap = false;
    if (mapped == nullptr) {
        if (vmaMapMemory(context_->allocator(), instance_allocation_[slot], &mapped) !=
            VK_SUCCESS) {
            return;
        }
        unmap = true;
    }
    size_t at = 0;
    for (const std::vector<MobInstance>& list : instances_) {
        if (list.empty()) continue;
        std::memcpy(static_cast<char*>(mapped) + at * sizeof(MobInstance), list.data(),
                    list.size() * sizeof(MobInstance));
        at += list.size();
    }
    vmaFlushAllocation(context_->allocator(), instance_allocation_[slot], 0, bytes);
    if (unmap) vmaUnmapMemory(context_->allocator(), instance_allocation_[slot]);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, instanced_pipeline_);
    uint32_t first = 0;
    for (size_t i = 0; i < instances_.size() && i < mob_meshes_.size(); ++i) {
        const uint32_t count = static_cast<uint32_t>(instances_[i].size());
        if (count == 0) continue;
        const MobMesh& mesh = mob_meshes_[i];
        if (mesh.buffer != VK_NULL_HANDLE && mesh.vertices > 0) {
            const VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.buffer, &offset);
            vkCmdDraw(cmd, mesh.vertices, count, 0, first);
        }
        first += count;
    }
}

void SkinPass::destroy_instanced() {
    if (context_ == nullptr) return;
    const VkDevice device = context_->device();
    if (instanced_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, instanced_pipeline_, nullptr);
        instanced_pipeline_ = VK_NULL_HANDLE;
    }
    for (MobMesh& mesh : mob_meshes_) {
        if (mesh.buffer != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), mesh.buffer, mesh.allocation);
        }
    }
    mob_meshes_.clear();
    instances_.clear();
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (instance_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), instance_buffer_[slot],
                            instance_allocation_[slot]);
            instance_buffer_[slot] = VK_NULL_HANDLE;
            instance_allocation_[slot] = VK_NULL_HANDLE;
            instance_capacity_[slot] = 0;
            instance_mapped_[slot] = nullptr;
        }
    }
    // The buffers a grown crowd replaced: safe here because the pass is being torn down, which
    // the caller only does on shutdown or a scene-pass rebuild (both wait for the device).
    for (const std::pair<VkBuffer, VmaAllocation>& retired : retired_instances_) {
        vmaDestroyBuffer(context_->allocator(), retired.first, retired.second);
    }
    retired_instances_.clear();
}

} // namespace vk1
