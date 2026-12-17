#include "tools/vk/vk_post.hpp"

#include "tools/vk/vk_context.hpp"

#include <cstdio>
#include <cstring>

// -----------------------------------------------------------------------------
// The chain's own objects: the two targets, the sampler, the descriptor layout, the
// params buffers and the pipelines. Kept apart from the frame walk so neither file has to
// hold both the plumbing and the order.
//
// Every pass reads the picture through one sampler and one layout, so a new effect is a
// fragment shader and a params block, not a second pipeline layout.
// -----------------------------------------------------------------------------

namespace vk1 {
namespace detail {

namespace {

VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "post: cannot open shader %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    std::vector<char> bytes;
    char buffer[4096];
    size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        bytes.insert(bytes.end(), buffer, buffer + got);
    }
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed || bytes.empty() || bytes.size() % 4 != 0) {
        std::fprintf(stderr, "post: shader %s is unreadable or not SPIR-V\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "post: vkCreateShaderModule failed for %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

// One image the chain can write and then sample. The pass clears it, so its contents are
// never loaded and only its layout matters.
bool make_target(Context& context, VkFormat format, VkExtent2D extent, VkImageUsageFlags usage,
                 VkImage& image, VmaAllocation& allocation, VkImageView& view) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {extent.width, extent.height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &info, &allocation_info, &image, &allocation,
                       nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "post: vmaCreateImage failed\n");
        return false;
    }
    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(context.device(), &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "post: vkCreateImageView failed\n");
        return false;
    }
    return true;
}

} // namespace

bool PostChain::create_targets() {
    const VkFormat format = context_->color_format();
    const VkExtent2D extent = context_->scene_extent();
    for (int32_t i = 0; i < 2; ++i) {
        if (!make_target(*context_, format, extent,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                             | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                         target_image_[i], target_allocation_[i], target_view_[i])) {
            return false;
        }
    }

    VkAttachmentDescription colour{};
    colour.format = format;
    colour.samples = VK_SAMPLE_COUNT_1_BIT;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colour.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colour.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colour.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &reference;

    // The read a pass does is the previous pass's write, and the read the next pass does is
    // this one's. Both waits are in the pass, so no barrier sits between the passes.
    VkSubpassDependency dependencies[2]{};
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

    VkRenderPassCreateInfo pass_info{};
    pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    pass_info.attachmentCount = 1;
    pass_info.pAttachments = &colour;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    pass_info.dependencyCount = 2;
    pass_info.pDependencies = dependencies;
    if (vkCreateRenderPass(context_->device(), &pass_info, nullptr, &target_pass_) != VK_SUCCESS) {
        std::fprintf(stderr, "post: vkCreateRenderPass failed\n");
        return false;
    }

    for (int32_t i = 0; i < 2; ++i) {
        VkFramebufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        info.renderPass = target_pass_;
        info.attachmentCount = 1;
        info.pAttachments = &target_view_[i];
        info.width = extent.width;
        info.height = extent.height;
        info.layers = 1;
        if (vkCreateFramebuffer(context_->device(), &info, nullptr, &target_framebuffer_[i])
            != VK_SUCCESS) {
            std::fprintf(stderr, "post: vkCreateFramebuffer failed\n");
            return false;
        }
    }
    return true;
}

bool PostChain::create_history() {
    const VkFormat format = context_->color_format();
    const VkExtent2D extent = context_->scene_extent();
    for (int32_t i = 0; i < 2; ++i) {
        if (!make_target(*context_, format, extent,
                         VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                             | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                         history_image_[i], history_allocation_[i], history_view_[i])) {
            return false;
        }
    }
    // A 1x1 black image for the passes that ask for a history before one exists: the first
    // frame of a trail starts on a black frame, as the game's blank frame does.
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = VK_FORMAT_R8G8B8A8_UNORM;
    info.extent = {1, 1, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context_->allocator(), &info, &allocation, &blank_image_,
                       &blank_allocation_, nullptr) != VK_SUCCESS) {
        return false;
    }
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = blank_image_;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = VK_FORMAT_R8G8B8A8_UNORM;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(context_->device(), &view, nullptr, &blank_view_) != VK_SUCCESS) {
        return false;
    }

    // Filled by a one-shot clear: it runs once, before the first frame, and a barrier takes
    // the image from the clear to the layout the sampler reads.
    const VkDevice device = context_->device();
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    bool ok = false;
    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = context_->graphics_queue_family();
    ok = vkCreateCommandPool(device, &pool_info, nullptr, &pool) == VK_SUCCESS;
    if (ok) {
        VkCommandBufferAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate_info.commandPool = pool;
        allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate_info.commandBufferCount = 1;
        ok = vkAllocateCommandBuffers(device, &allocate_info, &cmd) == VK_SUCCESS;
    }
    if (ok) {
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        ok = vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS;
    }
    if (ok) {
        VkImageMemoryBarrier to_clear{};
        to_clear.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_clear.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to_clear.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_clear.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_clear.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_clear.image = blank_image_;
        to_clear.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        to_clear.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &to_clear);
        VkClearColorValue black{};
        black.float32[3] = 1.0f;
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd, blank_image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1,
                             &range);
        VkImageMemoryBarrier to_read = to_clear;
        to_read.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_read.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &to_read);
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS;
    }
    if (ok) {
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        ok = vkCreateFence(device, &fence_info, nullptr, &fence) == VK_SUCCESS;
    }
    if (ok) {
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        ok = vkQueueSubmit(context_->queue(), 1, &submit, fence) == VK_SUCCESS
             && vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
    }
    if (fence != VK_NULL_HANDLE) vkDestroyFence(device, fence, nullptr);
    if (pool != VK_NULL_HANDLE) vkDestroyCommandPool(device, pool, nullptr);
    return ok;
}

bool post_pass_nearest(const std::string& shader) {
    // The game's own hints, read off the shaders: anime and grain sample the screen nearest;
    // blur, blur_downsample, godrays, crt, phosphor, invert and sepia are linear.
    return shader == "anime" || shader == "grain";
}

bool PostChain::create_pipelines(std::string& why) {
    const VkDevice device = context_->device();

    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = VK_FILTER_LINEAR;
    sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = 0.0f;
    if (vkCreateSampler(device, &sampler, nullptr, &sampler_) != VK_SUCCESS) {
        why = "vkCreateSampler";
        return false;
    }
    std::printf("[v1] sampler: post mag=linear min=linear\n");

    // The nearest twin, for the two passes the game declares `filter_nearest`. Same clamp and
    // same maxLod: the chain's targets have one level, so only the filtering differs.
    VkSamplerCreateInfo nearest{};
    nearest.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    nearest.magFilter = VK_FILTER_NEAREST;
    nearest.minFilter = VK_FILTER_NEAREST;
    nearest.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    nearest.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    nearest.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    nearest.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    nearest.maxLod = 0.0f;
    if (vkCreateSampler(device, &nearest, nullptr, &sampler_nearest_) != VK_SUCCESS) {
        why = "vkCreateSampler (post nearest)";
        return false;
    }
    std::printf("[v1] sampler: post_nearest mag=nearest min=nearest\n");

    // Four bindings: the picture a pass reads, its params, the frame before this one and the
    // scene pass's depth. The depth is the newest, and the passes that do not name it in their
    // shader still get their own set written with a 1x1 stand-in, so every set is complete.
    VkDescriptorSetLayoutBinding bindings[4]{};
    for (int32_t i = 0; i < 4; ++i) {
        bindings[i].binding = static_cast<uint32_t>(i);
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        bindings[i].descriptorType = i == 1 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                            : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 4;
    layout_info.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &layout_info, nullptr, &set_layout_) != VK_SUCCESS) {
        why = "vkCreateDescriptorSetLayout (post)";
        return false;
    }

    VkPipelineLayoutCreateInfo pipeline_layout{};
    pipeline_layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline_layout.setLayoutCount = 1;
    pipeline_layout.pSetLayouts = &set_layout_;
    if (vkCreatePipelineLayout(device, &pipeline_layout, nullptr, &layout_) != VK_SUCCESS) {
        why = "vkCreatePipelineLayout (post)";
        return false;
    }

    // kMaxPasses sets and two more: the composite and room for a frame that swaps a set.
    VkDescriptorPoolSize sizes[2]{};
    sizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    sizes[0].descriptorCount = kMaxPasses * 3 + 6;
    sizes[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    sizes[1].descriptorCount = kMaxPasses + 2;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = kMaxPasses + 2;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        why = "vkCreateDescriptorPool (post)";
        return false;
    }

    VkDescriptorSetLayout layouts[kMaxPasses + 1]{};
    for (int32_t i = 0; i < kMaxPasses + 1; ++i) {
        layouts[i] = set_layout_;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = kMaxPasses;
    allocate.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(device, &allocate, pass_set_) != VK_SUCCESS) {
        why = "vkAllocateDescriptorSets (post)";
        return false;
    }
    VkDescriptorSetAllocateInfo composite_allocate{};
    composite_allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    composite_allocate.descriptorPool = pool_;
    composite_allocate.descriptorSetCount = 1;
    composite_allocate.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(device, &composite_allocate, &composite_set_) != VK_SUCCESS) {
        why = "vkAllocateDescriptorSets (composite)";
        return false;
    }

    for (int32_t i = 0; i < kMaxPasses; ++i) {
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = sizeof(PostParams);
        buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VmaAllocationCreateInfo allocation{};
        allocation.usage = VMA_MEMORY_USAGE_AUTO;
        allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                         | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo result{};
        if (vmaCreateBuffer(context_->allocator(), &buffer, &allocation, &params_buffer_[i],
                            &params_allocation_[i], &result) != VK_SUCCESS) {
            why = "vmaCreateBuffer (post params)";
            return false;
        }
        params_mapped_[i] = result.pMappedData;
    }
    return true;
}

VkPipeline PostChain::pipeline_for(const std::string& shader, VkRenderPass pass) {
    for (const Pipeline& known : pipelines_) {
        if (known.shader == shader) {
            return known.pipeline;
        }
    }
    const VkDevice device = context_->device();
    const VkShaderModule vert = load_shader(device, shader_dir_ + "/post.vert.spv");
    const VkShaderModule frag = load_shader(device, shader_dir_ + "/" + shader + ".frag.spv");
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vert != VK_NULL_HANDLE && frag != VK_NULL_HANDLE) {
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
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{};
        depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depth.depthTestEnable = VK_FALSE;
        depth.depthCompareOp = VK_COMPARE_OP_ALWAYS;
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
        info.layout = layout_;
        info.renderPass = pass;
        info.subpass = 0;
        if (vkCreateGraphicsPipelines(device, context_->pipeline_cache(), 1, &info, nullptr,
                                      &pipeline) != VK_SUCCESS) {
            std::fprintf(stderr, "post: pipeline for %s failed\n", shader.c_str());
            pipeline = VK_NULL_HANDLE;
        }
    }
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
    pipelines_.push_back(Pipeline{shader, pipeline});
    return pipeline;
}

} // namespace detail
} // namespace vk1
