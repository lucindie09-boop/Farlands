// The hand's pipeline, moved verbatim out of `vk_viewmodel.cpp` at the 500-line cap,
// plus the per-slot descriptor repair and frame-uniform write `draw` runs inside the
// frame window -- they live here because `vk_viewmodel_setup.cpp` and
// `vk_viewmodel.cpp` are both at the cap.

#include "tools/vk/vk_viewmodel.hpp"
#include "tools/vk/vk_viewmodel_internal.hpp"

#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {
namespace viewmodel {

// One image, one upload, one waited-on submit: moved verbatim out of
// `vk_viewmodel_setup.cpp` at the 500-line cap.
bool upload_skin_image(Context& context, int32_t width, int32_t height,
                       const uint8_t* pixels, VkImage& image, VmaAllocation& allocation,
                       VkImageView& view) {
    const VkDevice device = context.device();
    const VkFormat format = VK_FORMAT_R8G8B8A8_SRGB;
    const VkDeviceSize bytes =
        static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * 4u;
    if (width <= 0 || height <= 0 || pixels == nullptr) {
        return false;
    }

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = format;
    image_info.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo image_allocation{};
    image_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &image_info, &image_allocation, &image, &allocation,
                       nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: vmaCreateImage failed for the skin\n");
        return false;
    }

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = bytes;
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    VmaAllocationCreateInfo staging_info{};
    staging_info.usage = VMA_MEMORY_USAGE_AUTO;
    staging_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    bool uploaded = false;
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &staging_info, &staging,
                        &staging_allocation, nullptr) == VK_SUCCESS) {
        void* mapped = nullptr;
        if (vmaMapMemory(context.allocator(), staging_allocation, &mapped) == VK_SUCCESS) {
            std::memcpy(mapped, pixels, static_cast<std::size_t>(bytes));
            vmaUnmapMemory(context.allocator(), staging_allocation);
            uploaded = true;
        }
    }
    if (uploaded) {
        uploaded = false;
        VkCommandPoolCreateInfo pool_create{};
        pool_create.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_create.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_create.queueFamilyIndex = context.graphics_queue_family();
        VkCommandPool pool = VK_NULL_HANDLE;
        if (vkCreateCommandPool(device, &pool_create, nullptr, &pool) == VK_SUCCESS) {
            VkCommandBufferAllocateInfo allocate{};
            allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            allocate.commandPool = pool;
            allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            allocate.commandBufferCount = 1;
            VkCommandBuffer cmd = VK_NULL_HANDLE;
            if (vkAllocateCommandBuffers(device, &allocate, &cmd) == VK_SUCCESS) {
                VkCommandBufferBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                vkBeginCommandBuffer(cmd, &begin);
                VkImageMemoryBarrier to_transfer{};
                to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                to_transfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.image = image;
                to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                     &to_transfer);
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {static_cast<uint32_t>(width),
                                      static_cast<uint32_t>(height), 1};
                vkCmdCopyBufferToImage(cmd, staging, image,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                VkImageMemoryBarrier to_shader = to_transfer;
                to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                                     nullptr, 1, &to_shader);
                vkEndCommandBuffer(cmd);
                VkSubmitInfo submit{};
                submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                submit.commandBufferCount = 1;
                submit.pCommandBuffers = &cmd;
                VkFenceCreateInfo fence_info{};
                fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
                VkFence fence = VK_NULL_HANDLE;
                vkCreateFence(device, &fence_info, nullptr, &fence);
                if (vkQueueSubmit(context.queue(), 1, &submit, fence) == VK_SUCCESS) {
                    vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
                    uploaded = true;
                }
                vkDestroyFence(device, fence, nullptr);
            }
            vkDestroyCommandPool(device, pool, nullptr);
        }
    }
    vmaDestroyBuffer(context.allocator(), staging, staging_allocation);
    if (!uploaded) {
        std::fprintf(stderr, "viewmodel: the skin image could not be uploaded\n");
        vmaDestroyImage(context.allocator(), image, allocation);
        image = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: vkCreateImageView failed for the skin\n");
        vmaDestroyImage(context.allocator(), image, allocation);
        image = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

VkPipeline create_pipeline(VkDevice device, VkPipelineCache cache, VkPipelineLayout layout,
                           VkRenderPass pass, VkShaderModule vert, VkShaderModule frag,
                           VkSampleCountFlagBits samples, bool depth_test,
                           VkCullModeFlagBits cull_mode) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = 9 * sizeof(float);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
    attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 3 * sizeof(float)};
    attributes[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT, 6 * sizeof(float)};
    attributes[3] = {3, 0, VK_FORMAT_R32_SFLOAT, 8 * sizeof(float)};
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 4;
    vertex_input.pVertexAttributeDescriptions = attributes;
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
    raster.cullMode = cull_mode;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    // The scene pass's count. The hand draws with depth off, but the pipeline still has to be
    // built for the pass it is recorded into, or it is not a valid pipeline for that pass.
    multisample.rasterizationSamples = samples;
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    // The arm draws with no depth at all (`viewmodel_shader.gdshader`'s
    // depth_test_disabled); the held block and item depth-test against the world, the
    // way the game's item shader does -- `depth_draw_always` writes, the test reads.
    depth.depthTestEnable = depth_test ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = depth_test ? VK_TRUE : VK_FALSE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blend_attachment{};
    blend_attachment.blendEnable = VK_FALSE;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                                    | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_attachment;
    const VkDynamicState dynamic_states[2] = {VK_DYNAMIC_STATE_VIEWPORT,
                                              VK_DYNAMIC_STATE_SCISSOR};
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
    info.layout = layout;
    info.renderPass = pass;
    info.subpass = 0;
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(device, cache, 1, &info, nullptr, &pipeline) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

} // namespace viewmodel

void Viewmodel::prepare_frame_slot(uint32_t slot) {
    const VkDevice device = context_->device();
    // The skins `set_skin` retired for this slot: its fence was waited in
    // `begin_frame`, so no frame still samples them through this slot's set.
    for (const RetiredSkin& retired : retired_skins_[slot]) {
        if (retired.view != VK_NULL_HANDLE) {
            vkDestroyImageView(device, retired.view, nullptr);
        }
        if (retired.image != VK_NULL_HANDLE) {
            vmaDestroyImage(context_->allocator(), retired.image, retired.allocation);
        }
    }
    retired_skins_[slot].clear();
    if (set_[slot] == VK_NULL_HANDLE) return;
    // Bindings 0 and 1 are the only ones that can move under a recorded frame:
    // `update` rewrites the block array's view and `set_skin` the atlas, both
    // before `begin_frame`, while the OTHER slot's submission may still read the
    // old image through its own set. Repair this slot's set here -- inside the
    // window, before `vkCmdBindDescriptorSets` -- and only where it differs.
    const bool block_changed = bound_block_view_[slot] != block_view_ ||
                               bound_block_sampler_[slot] != block_sampler_;
    const bool skin_changed = bound_skin_view_[slot] != skin_view_;
    if (!block_changed && !skin_changed) return;
    VkDescriptorImageInfo block_info{};
    VkDescriptorImageInfo skin_info{};
    VkWriteDescriptorSet writes[2]{};
    uint32_t count = 0;
    if (block_changed) {
        block_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        block_info.imageView = block_view_;
        block_info.sampler = block_sampler_;
        writes[count].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[count].dstSet = set_[slot];
        writes[count].dstBinding = 0;
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[count].pImageInfo = &block_info;
        ++count;
    }
    if (skin_changed) {
        skin_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        skin_info.imageView = skin_view_;
        skin_info.sampler = skin_sampler_;
        writes[count].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[count].dstSet = set_[slot];
        writes[count].dstBinding = 1;
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[count].pImageInfo = &skin_info;
        ++count;
    }
    vkUpdateDescriptorSets(device, count, writes, 0, nullptr);
    if (block_changed) {
        bound_block_view_[slot] = block_view_;
        bound_block_sampler_[slot] = block_sampler_;
    }
    if (skin_changed) bound_skin_view_[slot] = skin_view_;
}

void Viewmodel::write_frame_uniforms(uint32_t slot, const Camera& camera) {
    // The frame uniforms, written once a draw into this slot's own buffer: the eased
    // cell light and the camera basis. The fragment stage rebuilds the hand's world
    // position from the view-space vertex with them, which is what the player glow
    // and the entity lights measure their falloff against. `camera_basis` is the
    // drawn basis -- lean included, the way the game's viewmodel inherits its
    // camera's -- and `back` is the view's -Z.
    float forward[3];
    float right[3];
    float up[3];
    camera_basis(camera, forward, right, up);
    float frame_data[16];
    for (int channel = 0; channel < 4; ++channel) {
        frame_data[channel] = eye_light_[channel];
    }
    for (int channel = 0; channel < 3; ++channel) {
        frame_data[4 + channel] = right[channel];
        frame_data[8 + channel] = up[channel];
        frame_data[12 + channel] = -forward[channel];
    }
    frame_data[7] = frame_data[11] = frame_data[15] = 0.0f;
    void* mapped = nullptr;
    if (frame_buffer_[slot] != VK_NULL_HANDLE &&
        vmaMapMemory(context_->allocator(), frame_allocation_[slot], &mapped)
            == VK_SUCCESS) {
        std::memcpy(mapped, frame_data, sizeof(frame_data));
        vmaUnmapMemory(context_->allocator(), frame_allocation_[slot]);
    }
}

} // namespace detail
} // namespace vk1
