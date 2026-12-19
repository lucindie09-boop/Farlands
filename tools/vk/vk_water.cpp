// The water pipeline. See vk_water.hpp for why it is a second pipeline at all.
//
// The state is the chunk pipeline's with three differences, all of them the game's own
// rendering mode for the water material (`blend_mix, unshaded, cull_back,
// depth_draw_always` plus vulkan's equivalent of a mix blend):
//   * ALPHA BLENDING on, source alpha over one-minus-source alpha, which is what lets a
//     lake be seen through;
//   * depth WRITE still on, because the game's water material sets `depth_draw_always`
//     and its comment records what happens without it -- a side face behind a top face
//     draws anyway, so a lava pool's walls show through its own surface;
//   * the colours are not written to alpha: the swapchain has no alpha channel worth
//     writing and a blended fragment's alpha is its coverage.

#include "tools/vk/vk_water.hpp"

#include "src/render/render_device.hpp"
#include "tools/vk/vk_context.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {

namespace {

VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "water pipeline: cannot open shader %s\n", path.c_str());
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
        std::fprintf(stderr, "water pipeline: shader %s is unreadable or not SPIR-V\n",
                     path.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "water pipeline: vkCreateShaderModule failed for %s\n",
                     path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

// The four streams are the engine's own, exactly as the chunk pipeline reads them; the
// table lives in render/render_device.hpp, which is why the formats are translated the
// same way rather than typed out again.
VkFormat vk_format(VoxelEngine::render::AttributeFormat format) {
    switch (format) {
        case VoxelEngine::render::AttributeFormat::kFloat32x3:
            return VK_FORMAT_R32G32B32_SFLOAT;
        case VoxelEngine::render::AttributeFormat::kUnorm8x4:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case VoxelEngine::render::AttributeFormat::kHalf2:
            return VK_FORMAT_R16G16_SFLOAT;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

uint32_t attribute_location(VoxelEngine::render::AttributeUsage usage) {
    switch (usage) {
        case VoxelEngine::render::AttributeUsage::kPosition:
            return 0;
        case VoxelEngine::render::AttributeUsage::kLight:
            return 1;
        case VoxelEngine::render::AttributeUsage::kMaterial:
            return 2;
        case VoxelEngine::render::AttributeUsage::kUv:
            return 3;
        default:
            return 4;
    }
}

} // namespace

bool WaterPipeline::create(Context& context, VkDescriptorSetLayout texture_layout,
                           VkDescriptorSetLayout environment_layout, const char* shader_dir) {
    context_ = &context;
    texture_layout_ = texture_layout;
    environment_layout_ = environment_layout;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "bin/vk";
    const VkDevice device = context.device();

    // Same sets, same push constant as the chunk pipeline: a water surface is drawn with
    // the same origin, its view-projection likewise the environment's.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = 16;

    const VkDescriptorSetLayout sets[2] = {texture_layout, environment_layout};
    const uint32_t set_count = environment_layout != VK_NULL_HANDLE ? 2u : 1u;
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = set_count;
    layout_info.pSetLayouts = sets;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "water pipeline: vkCreatePipelineLayout failed\n");
        return false;
    }
    return build_pipeline(context.scene_pass());
}

void WaterPipeline::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE) {
        return;
    }
    if (stamp_.matches(pass, generation)) {
        return;
    }
    vkDestroyPipeline(context_->device(), pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (build_pipeline(pass)) {
        detail::report_scene_pass_rebuild("water");
    }
}

bool WaterPipeline::build_pipeline(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert = load_shader(device, shader_dir_ + "/water.vert.spv");
    const VkShaderModule frag = load_shader(device, shader_dir_ + "/water.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    static_assert(VoxelEngine::render::kChunkStreamCount == 4, "the water pipeline describes four streams");
    VkVertexInputBindingDescription bindings[VoxelEngine::render::kChunkStreamCount]{};
    VkVertexInputAttributeDescription attributes[VoxelEngine::render::kChunkStreamCount]{};
    for (uint32_t i = 0; i < VoxelEngine::render::kChunkStreamCount; ++i) {
        bindings[i].binding = i;
        bindings[i].stride = VoxelEngine::render::kChunkStreamStrides[i];
        bindings[i].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        attributes[i].binding = i;
        attributes[i].location = attribute_location(VoxelEngine::render::kChunkStreamUsages[i]);
        attributes[i].format = vk_format(VoxelEngine::render::kChunkStreamFormats[i]);
        attributes[i].offset = 0;
        if (attributes[i].format == VK_FORMAT_UNDEFINED) {
            std::fprintf(stderr, "water pipeline: stream %u has no Vulkan format\n", i);
            vkDestroyShaderModule(device, vert, nullptr);
            vkDestroyShaderModule(device, frag, nullptr);
            return false;
        }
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
    vertex_input.vertexBindingDescriptionCount = VoxelEngine::render::kChunkStreamCount;
    vertex_input.pVertexBindingDescriptions = bindings;
    vertex_input.vertexAttributeDescriptionCount = VoxelEngine::render::kChunkStreamCount;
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
    raster.cullMode = VK_CULL_MODE_BACK_BIT;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    // The scene pass's count: a blended surface is antialiased by coverage like any other.
    multisample.rasterizationSamples = context_->sample_count_flag();

    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;  // the game's depth_draw_always, see the header
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depth.depthBoundsTestEnable = VK_FALSE;
    depth.stencilTestEnable = VK_FALSE;

    // Godot's `blend_mix`: source alpha over one minus source alpha.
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
    info.renderPass = pass;
    info.subpass = 0;

    const VkResult result =
        vkCreateGraphicsPipelines(device, context_->pipeline_cache(), 1, &info, nullptr,
                                  &pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "water pipeline: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

void WaterPipeline::destroy() {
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
    context_ = nullptr;
}

void WaterPipeline::bind(VkCommandBuffer cmd) const {
    if (pipeline_ != VK_NULL_HANDLE) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    }
}

} // namespace vk1
