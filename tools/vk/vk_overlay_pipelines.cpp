// The overlay's pipelines: the SPIR-V loader and the three pipeline objects -- the marks'
// blended one, the solid quads' depth-writing one and the pose path's additive,
// depth-free one. Split from vk_overlay.cpp at the line cap; see vk_overlay.hpp.

#include "tools/vk/vk_overlay.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_overlay_internal.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {

VkShaderModule overlay_load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "overlay: cannot open shader %s\n", path.c_str());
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
        std::fprintf(stderr, "overlay: shader %s is unreadable or not SPIR-V\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vkCreateShaderModule failed for %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

bool Overlay::build_pipelines(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert = overlay_load_shader(device, shader_dir_ + "/overlay.vert.spv");
    const VkShaderModule frag = overlay_load_shader(device, shader_dir_ + "/overlay.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = kFloatsPerVertex * sizeof(float);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[2]{};
    attributes[0].binding = 0;
    attributes[0].location = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = 0;
    attributes[1].binding = 0;
    attributes[1].location = 1;
    attributes[1].format = VK_FORMAT_R32G32B32A32_SFLOAT;
    attributes[1].offset = 3 * sizeof(float);

    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 2;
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

    // Both faces: the outline's edge quads face outwards in every direction, and half
    // of them would vanish under a back-face test. The crosshair's quads are wound
    // either way depending on which side of the centre the span is on.
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    // The scene pass's count: a thin outline is the other shape MSAA is for, and a mark whose
    // coverage blend ran at one sample would edge the antialiased terrain beside it.
    multisample.rasterizationSamples = context_->sample_count_flag();

    // Tested against the world's depth so a box behind a hill is hidden, but never
    // written: the mark must not occlude anything, and the crosshair sits at the near
    // plane where a write would be meaningless.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_FALSE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depth.depthBoundsTestEnable = VK_FALSE;
    depth.stencilTestEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blend_attachment{};
    // The opacity rows are alpha, so the marks blend over what they cover instead of
    // punching a hole in it.
    blend_attachment.blendEnable = VK_TRUE;
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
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
    info.renderPass = pass;
    info.subpass = 0;

    // The pose path's pipeline: the game's marker material in Vulkan terms. Additive, so the
    // blend is src*alpha + dst (a route's overlapping cells brighten instead of covering each
    // other), and no depth test or write at all, so a marker inside a hill still reads --
    // `pose_clone_debug.cpp:202-211` sets the same three flags for the same reason.
    VkPipelineDepthStencilStateCreateInfo path_depth = depth;
    path_depth.depthTestEnable = VK_FALSE;
    path_depth.depthWriteEnable = VK_FALSE;
    VkPipelineColorBlendAttachmentState path_blend_attachment = blend_attachment;
    path_blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    path_blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    path_blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    path_blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    VkPipelineColorBlendStateCreateInfo path_blend = blend;
    path_blend.pAttachments = &path_blend_attachment;
    VkGraphicsPipelineCreateInfo path_info = info;
    path_info.pDepthStencilState = &path_depth;
    path_info.pColorBlendState = &path_blend;

    const VkResult result =
        vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    // The same pipeline with the depth write on, for a figure built from quads -- the body. A
    // mark must not occlude anything, so its depth is only tested; a figure's own faces must
    // occlude each other, or its near faces are painted over by its far ones.
    VkPipelineDepthStencilStateCreateInfo solid_depth = depth;
    solid_depth.depthWriteEnable = VK_TRUE;
    VkGraphicsPipelineCreateInfo solid_info = info;
    solid_info.pDepthStencilState = &solid_depth;
    const VkResult solid_result =
        vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &solid_info, nullptr,
                                  &solid_pipeline_);
    const VkResult path_result =
        vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &path_info, nullptr,
                                  &path_pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS || solid_result != VK_SUCCESS || path_result != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vkCreateGraphicsPipelines failed (%d, %d, %d)\n",
                     static_cast<int>(result), static_cast<int>(solid_result),
                     static_cast<int>(path_result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

} // namespace vk1
