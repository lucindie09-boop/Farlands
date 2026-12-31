#include "src/client/render/vk_post.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_post_internal.hpp"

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

// The image maker the targets and the history pair share is `post_make_target`
// in vk_post_internal.hpp; only the shader loader is local to this file.

} // namespace

bool PostChain::create_targets() {
    const VkFormat format = context_->color_format();
    const VkExtent2D extent = context_->scene_extent();
    for (int32_t i = 0; i < 2; ++i) {
        if (!post_make_target(*context_, format, extent,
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

bool post_pass_nearest(const std::string& shader) {
    // anime and grain sample the screen nearest;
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

    // The nearest twin, for the two passes `post_pass_nearest` names. Same clamp and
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

    // Six bindings: the picture a pass reads, its params, the frame before this one, the
    // scene pass's depth, and the god rays' heightfield and horizon. The depth is the
    // newest of the images, and the passes that do not name any of them in their shader
    // still get their own set written with 1x1 stand-ins, so every set is complete.
    VkDescriptorSetLayoutBinding bindings[6]{};
    for (int32_t i = 0; i < 6; ++i) {
        bindings[i].binding = static_cast<uint32_t>(i);
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        bindings[i].descriptorType = i == 1 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                            : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 6;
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

    // Per in-flight slot: kMaxPasses pass sets and two more -- the composite and room for
    // a frame that swaps a set -- so every count is multiplied by the slot count.
    VkDescriptorPoolSize sizes[2]{};
    sizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    sizes[0].descriptorCount = (kMaxPasses * 5 + 10) * Context::kFrameSlots;
    sizes[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    sizes[1].descriptorCount = (kMaxPasses + 2) * Context::kFrameSlots;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = (kMaxPasses + 2) * Context::kFrameSlots;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        why = "vkCreateDescriptorPool (post)";
        return false;
    }

    constexpr uint32_t kPassSets = static_cast<uint32_t>(kMaxPasses) * Context::kFrameSlots;
    VkDescriptorSetLayout layouts[kPassSets]{};
    for (uint32_t i = 0; i < kPassSets; ++i) {
        layouts[i] = set_layout_;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = kPassSets;
    allocate.pSetLayouts = layouts;
    // `pass_set_` is [slot][pass] and contiguous, so one call fills every slot's sets.
    if (vkAllocateDescriptorSets(device, &allocate, pass_set_[0]) != VK_SUCCESS) {
        why = "vkAllocateDescriptorSets (post)";
        return false;
    }
    VkDescriptorSetAllocateInfo composite_allocate{};
    composite_allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    composite_allocate.descriptorPool = pool_;
    composite_allocate.descriptorSetCount = Context::kFrameSlots;
    composite_allocate.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(device, &composite_allocate, composite_set_) != VK_SUCCESS) {
        why = "vkAllocateDescriptorSets (composite)";
        return false;
    }

    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (!create_slot_params(slot)) {
            why = "vmaCreateBuffer (post params)";
            return false;
        }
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
