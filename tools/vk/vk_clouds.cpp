// The cloud pass. See vk_clouds.hpp for what is the game's and what is V1's.

#include "tools/vk/vk_clouds.hpp"

#include "godot_bindings/cloud_layer_internal.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_environment.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The mask the game's generation thread builds, from the same seed: 512x512 bytes,
// 1 where a cloud texel is. `covered` reports how many, which is the one number that
// says the tile is a cloud field and not an empty or a solid sheet.
std::vector<uint8_t> build_mask(int32_t& covered) {
    const std::vector<float> values = CloudLayerDetail::cloud_values(CloudLayerDetail::kNoiseSeed);
    const std::vector<uint8_t> mask =
        CloudLayerDetail::generate_mask(values, CloudLayerDetail::kCloudThreshold);
    covered = CloudLayerDetail::count_above(values, CloudLayerDetail::kCloudThreshold);
    return mask;
}

VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "clouds: cannot open shader %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    std::vector<char> bytes;
    char buffer[4096];
    size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        bytes.insert(bytes.end(), buffer, buffer + got);
    }
    std::fclose(file);
    if (bytes.empty() || bytes.size() % 4 != 0) {
        std::fprintf(stderr, "clouds: shader %s is not SPIR-V\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreateShaderModule failed for %s\n", path.c_str());
    }
    return module;
}

// A graphics queue family: `Context` does not publish the one its queue came from, so
// this picks the first family with the graphics bit (vk_texture.cpp's rule).
uint32_t pick_graphics_family(VkPhysicalDevice physical) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
    for (uint32_t i = 0; i < count; ++i) {
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u) {
            return i;
        }
    }
    return UINT32_MAX;
}

} // namespace

bool CloudPass::create(Context& context, const char* shader_dir) {
    context_ = &context;
    const VkDevice device = context.device();
    const std::string dir = shader_dir != nullptr ? shader_dir : "bin/vk";

    // The mask first: a 512x512 RGBA8 image with the coverage in every channel, so
    // the shader's `texture(...).a` is the game's `mask`, and a texel outside a cloud
    // is a transparent black one.
    const int32_t side = kCloudMaskSize;
    int32_t covered = 0;
    const std::vector<uint8_t> mask = build_mask(covered);
    if (static_cast<int32_t>(mask.size()) != side * side) {
        std::fprintf(stderr, "clouds: the mask came back the wrong size\n");
        return false;
    }
    covered_texels_ = covered;
    // The same number the game's generation thread reports: how much of the tile is
    // cloud. A zero here is an empty sky, not a broken pass.
    std::printf("[v1] clouds: %d of %d texels covered at %d px, height %.0f, span %.0f\n",
                covered, side * side, side, static_cast<double>(kCloudHeight),
                static_cast<double>(CloudLayerDetail::kCloudSpan));
    std::fflush(stdout);
    mask_pixels_.assign(static_cast<std::size_t>(side * side * 4), 0);
    for (int32_t i = 0; i < side * side; ++i) {
        const uint8_t value = mask[static_cast<std::size_t>(i)] != 0 ? 255 : 0;
        for (int channel = 0; channel < 4; ++channel) {
            mask_pixels_[static_cast<std::size_t>(i * 4 + channel)] = value;
        }
    }

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    image_info.extent = {static_cast<uint32_t>(side), static_cast<uint32_t>(side), 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo image_allocation{};
    image_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &image_info, &image_allocation, &image_,
                       &allocation_, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vmaCreateImage failed\n");
        return false;
    }

    // Uploaded through a staging buffer and one waited-on submit, like the texture
    // array: this runs once, at startup.
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(mask_pixels_.size());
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
            std::memcpy(mapped, mask_pixels_.data(), static_cast<std::size_t>(bytes));
            vmaUnmapMemory(context.allocator(), staging_allocation);
            uploaded = true;
        }
    }
    if (uploaded) {
        uploaded = false;
        VkCommandPoolCreateInfo pool_create{};
        pool_create.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_create.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        // The upload queue must belong to the pool's family, which is what the picker
        // above answers; a wrong index is what makes vkCreateCommandPool fail.
        pool_create.queueFamilyIndex = pick_graphics_family(context.physical_device());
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
                to_transfer.image = image_;
                to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
                                     1, &to_transfer);
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {static_cast<uint32_t>(side), static_cast<uint32_t>(side), 1};
                vkCmdCopyBufferToImage(cmd, staging, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       1, &region);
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
        std::fprintf(stderr, "clouds: the mask could not be uploaded\n");
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image_;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &view_info, nullptr, &view_) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreateImageView failed\n");
        return false;
    }

    // Nearest with repeat: the game's `filter_nearest, repeat_enable`, and what keeps
    // a cloud edge a block edge rather than a blur.
    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_NEAREST;
    sampler_info.minFilter = VK_FILTER_NEAREST;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    if (vkCreateSampler(device, &sampler_info, nullptr, &sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreateSampler failed\n");
        return false;
    }

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 1;
    set_info.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &set_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreateDescriptorSetLayout failed\n");
        return false;
    }
    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = 1;
    VkDescriptorPoolCreateInfo descriptor_pool{};
    descriptor_pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    descriptor_pool.maxSets = 1;
    descriptor_pool.poolSizeCount = 1;
    descriptor_pool.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(device, &descriptor_pool, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreateDescriptorPool failed\n");
        return false;
    }
    VkDescriptorSetAllocateInfo set_allocate{};
    set_allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    set_allocate.descriptorPool = pool_;
    set_allocate.descriptorSetCount = 1;
    set_allocate.pSetLayouts = &set_layout_;
    if (vkAllocateDescriptorSets(device, &set_allocate, &set_) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkAllocateDescriptorSets failed\n");
        return false;
    }
    VkDescriptorImageInfo image_descriptor{};
    image_descriptor.sampler = sampler_;
    image_descriptor.imageView = view_;
    image_descriptor.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set_;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_descriptor;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);

    const VkShaderModule vert = load_shader(device, dir + "/clouds.vert.spv");
    const VkShaderModule frag = load_shader(device, dir + "/clouds.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    // 64 (matrix) + 16 (origin and half size) + 16 (colour and opacity) + 16 (wind).
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    push.offset = 0;
    push.size = 112;
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &set_layout_;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreatePipelineLayout failed\n");
        vkDestroyShaderModule(device, vert, nullptr);
        vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;  // the game's `cull_disabled`
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    // The game's cloud material is `depth_draw_never`: the sheet is tested against
    // the world already drawn but writes nothing, so a mountain behind it still wins.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_FALSE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blend_attachment{};
    blend_attachment.blendEnable = VK_TRUE;
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                                    | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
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
    info.renderPass = context.render_pass();
    const VkResult result =
        vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    return true;
}

void CloudPass::update_environment(const FrameEnvironment& environment) {
    sun_elevation_ = environment.sun_direction[1];
}

void CloudPass::draw(VkCommandBuffer cmd, const float view_projection[16], float eye_x,
                     float eye_z, float seconds) {
    if (pipeline_ == VK_NULL_HANDLE || cloud_layers_ <= 0) {
        return;
    }
    // The game's own colour rule: the night colour lerped toward the day colour by
    // the sun's elevation, between the two knots its constants name. The two rows on the
    // Lighting page decide the two ends.
    constexpr float kNight = -0.08f;
    constexpr float kDay = 0.08f;
    float blend = (sun_elevation_ - kNight) / (kDay - kNight);
    blend = blend < 0.0f ? 0.0f : (blend > 1.0f ? 1.0f : blend);
    const float red = night_color_.r + (day_color_.r - night_color_.r) * blend;
    const float green = night_color_.g + (day_color_.g - night_color_.g) * blend;
    const float blue = night_color_.b + (day_color_.b - night_color_.b) * blend;

    struct Push {
        float view_projection[16];
        float origin[4];   // xyz tile origin (y = cloud height), w half size
        float params[4];   // xyz colour (night black to day white), w opacity
        float motion[4];   // xy wind offset in blocks
    } push{};
    std::memcpy(push.view_projection, view_projection, sizeof(push.view_projection));
    // Snapped to the game's 3,072-block tile grid: the mask is sampled in world space,
    // so a snapped quad samples the same texels however the camera moves.
    const float tile = CloudLayerDetail::kCloudTile;
    push.origin[0] = static_cast<float>(static_cast<int64_t>(eye_x / tile)) * tile;
    push.origin[2] = static_cast<float>(static_cast<int64_t>(eye_z / tile)) * tile;
    push.origin[3] = kCloudSize * 0.5f;
    push.params[0] = red;
    push.params[1] = green;
    push.params[2] = blue;
    push.params[3] = kCloudOpacity;
    // The wind the game's node carries: it moves the whole volume, so the mask drifts
    // over the world instead of the walls sliding with the player.
    push.motion[0] = seconds * kWindSpeed;
    push.motion[1] = 0.0f;

    VkDescriptorSet sets[1] = {set_};
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, sets, 0,
                            nullptr);
    // Every layer is the same quad at its own height: the game draws a stack of them and
    // the Lighting page's count and spacing decide how many and how far apart.
    for (int32_t layer = 0; layer < cloud_layers_; ++layer) {
        push.origin[1] = kCloudHeight + cloud_layer_spacing_ * static_cast<float>(layer);
        vkCmdPushConstants(cmd, layout_,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           static_cast<uint32_t>(sizeof(push)), &push);
        vkCmdDraw(cmd, 4, 1, 0, 0);
    }
}

void CloudPass::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, layout_, nullptr);
        layout_ = VK_NULL_HANDLE;
    }
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
        set_ = VK_NULL_HANDLE;
    }
    if (set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
        set_layout_ = VK_NULL_HANDLE;
    }
    if (sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }
    if (view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, view_, nullptr);
        view_ = VK_NULL_HANDLE;
    }
    if (image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), image_, allocation_);
        image_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

} // namespace detail
} // namespace vk1
