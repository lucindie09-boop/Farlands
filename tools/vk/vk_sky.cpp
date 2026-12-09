// The sky pass's Vulkan side. See vk_sky.hpp for what it draws and why there is no
// geometry: the colour of a sky depends only on the direction a pixel looks in.

#include "tools/vk/vk_sky.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_scene.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace {

VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "sky: cannot open shader %s\n", path.c_str());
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
        std::fprintf(stderr, "sky: shader %s is unreadable or not SPIR-V\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateShaderModule failed for %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace

bool SkyPass::create(Context& context, VkDescriptorSetLayout environment_layout,
                     const char* shader_dir) {
    context_ = &context;
    const VkDevice device = context.device();
    const std::string dir = shader_dir != nullptr ? shader_dir : "bin/vk";

    const VkShaderModule vert = load_shader(device, dir + "/sky.vert.spv");
    const VkShaderModule frag = load_shader(device, dir + "/sky.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    // Set 1 is the environment, the same layout the chunk pipeline binds; set 0 is
    // declared empty because a shader may not use a set index without the pipeline
    // layout carrying every index below it.
    VkDescriptorSetLayoutCreateInfo empty_info{};
    empty_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    empty_info.bindingCount = 0;
    if (vkCreateDescriptorSetLayout(device, &empty_info, nullptr, &empty_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateDescriptorSetLayout failed\n");
        vkDestroyShaderModule(device, vert, nullptr);
        vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    const VkDescriptorSetLayout sets[2] = {empty_layout_, environment_layout};
    // Three vec4s: the camera's forward, and its right and up already scaled.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = 48;

    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = sets;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreatePipelineLayout failed\n");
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

    // No vertex input at all: the triangle is built from gl_VertexIndex.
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

    // No depth at all: the sky is the background, and the world drawn after it with
    // a depth test is what decides who wins -- never the sky.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_FALSE;
    depth.depthWriteEnable = VK_FALSE;
    depth.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    depth.stencilTestEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blend_attachment{};
    blend_attachment.blendEnable = VK_FALSE;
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
    info.subpass = 0;

    const VkResult result =
        vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    return true;
}

void SkyPass::destroy() {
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
    if (empty_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, empty_layout_, nullptr);
        empty_layout_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

void SkyPass::draw(VkCommandBuffer cmd, const detail::Camera& camera, VkExtent2D extent,
                   VkDescriptorSet environment) {
    if (pipeline_ == VK_NULL_HANDLE || cmd == VK_NULL_HANDLE) {
        return;
    }
    float forward[3] = {0.0f, 0.0f, -1.0f};
    float right[3] = {1.0f, 0.0f, 0.0f};
    float up[3] = {0.0f, 1.0f, 0.0f};
    detail::camera_basis(camera, forward, right, up);

    const float aspect = extent.height > 0 ? static_cast<float>(extent.width) /
                                                 static_cast<float>(extent.height)
                                           : 1.0f;
    const float tan_half = std::tan(detail::kFieldOfViewDegrees * detail::kDegreesToRadians * 0.5f);
    struct Push {
        float forward[4];
        float right[4];
        float up[4];
    } push{};
    for (int i = 0; i < 3; ++i) {
        push.forward[i] = forward[i];
        push.right[i] = right[i] * tan_half * aspect;
        push.up[i] = up[i] * tan_half;
    }
    push.forward[3] = tan_half;

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    if (environment != VK_NULL_HANDLE) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 1, 1, &environment,
                                0, nullptr);
    }
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                       static_cast<uint32_t>(sizeof(push)), &push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

} // namespace vk1
