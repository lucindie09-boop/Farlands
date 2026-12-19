// V1's chunk pipeline. Agent C's file; see vk_pipeline.hpp for the contract.
//
// The vertex input state is BUILT from `render::kChunkStream*` rather than
// written out by hand: the chunk mesher fills those four streams and the engine's
// Godot backend reads them, so a table typed out again here is a second source of
// truth that drifts the first time a stream changes.

#include "tools/vk/vk_pipeline.hpp"

#include "render/render_device.hpp"
#include "tools/vk/vk_context.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {

namespace {

// The mesher writes four streams, so this translation is exactly four bindings.
static_assert(render::kChunkStreamCount == 4, "the chunk pipeline describes four streams");

// `AttributeFormat` -> `VkFormat`. The formats that are not expressible here are
// the LOD surface's, which this pipeline is not for.
VkFormat vk_format(render::AttributeFormat format) {
    switch (format) {
        case render::AttributeFormat::kFloat32x3:
            return VK_FORMAT_R32G32B32_SFLOAT;
        case render::AttributeFormat::kUnorm8x4:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case render::AttributeFormat::kHalf2:
            return VK_FORMAT_R16G16_SFLOAT;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

// `AttributeUsage` -> the shader's `location`. The order is the engine's own
// (position, light, material, uv), which is also the order the mesher writes.
uint32_t attribute_location(render::AttributeUsage usage) {
    switch (usage) {
        case render::AttributeUsage::kPosition:
            return 0;
        case render::AttributeUsage::kLight:
            return 1;
        case render::AttributeUsage::kMaterial:
            return 2;
        case render::AttributeUsage::kUv:
            return 3;
        default:
            return 4;
    }
}

// A SPIR-V blob from disk. The parent's SConstruct writes these next to the
// binary with the SDK's glslc, so a missing one is a build problem, not a
// runtime one -- say which file and stop rather than creating a module of
// garbage.
VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "chunk pipeline: cannot open shader %s\n", path.c_str());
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
        std::fprintf(stderr, "chunk pipeline: shader %s is unreadable or not SPIR-V\n",
                     path.c_str());
        return VK_NULL_HANDLE;
    }

    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "chunk pipeline: vkCreateShaderModule failed for %s\n",
                     path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace

bool ChunkPipeline::create(Context& context, VkDescriptorSetLayout texture_layout,
                           VkDescriptorSetLayout environment_layout, const char* shader_dir) {
    context_ = &context;
    texture_layout_ = texture_layout;
    environment_layout_ = environment_layout;
    // Stored, not just used: a rebuild against a new scene pass has to find the shaders again.
    shader_dir_ = shader_dir != nullptr ? shader_dir : "bin/vk";
    const VkDevice device = context.device();

    // Set 0 is the texture array the shader samples and set 1 the frame environment,
    // which now carries the view-projection too; the push constant is the drawable's
    // translation alone (16 bytes, vertex stage) -- the contract this file shares with
    // the render device and the scene driver.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = 16;

    const VkDescriptorSetLayout sets[2] = {texture_layout, environment_layout};
    const uint32_t set_count = environment_layout != VK_NULL_HANDLE ? 2u : 1u;
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = texture_layout != VK_NULL_HANDLE ? set_count : 0u;
    layout_info.pSetLayouts = sets;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "chunk pipeline: vkCreatePipelineLayout failed\n");
        return false;
    }
    return build_pipeline(context.scene_pass());
}

void ChunkPipeline::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE) {
        return;  // nothing built yet: the first draw builds it against that frame's pass
    }
    if (stamp_.matches(pass, generation)) {
        return;
    }
    // The pass this was built against no longer exists (an MSAA change rebuilt it). Only the
    // pipeline object names a pass, so only the pipeline object is rebuilt: the layout, the
    // descriptor sets and the vertex buffers are all independent of it.
    vkDestroyPipeline(context_->device(), pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (build_pipeline(pass)) {
        detail::report_scene_pass_rebuild("chunk");
    }
}

bool ChunkPipeline::build_pipeline(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert = load_shader(device, shader_dir_ + "/chunk.vert.spv");
    const VkShaderModule frag = load_shader(device, shader_dir_ + "/chunk.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    VkVertexInputBindingDescription bindings[render::kChunkStreamCount]{};
    VkVertexInputAttributeDescription attributes[render::kChunkStreamCount]{};
    for (uint32_t i = 0; i < render::kChunkStreamCount; ++i) {
        bindings[i].binding = i;
        bindings[i].stride = render::kChunkStreamStrides[i];
        bindings[i].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        attributes[i].binding = i;
        attributes[i].location = attribute_location(render::kChunkStreamUsages[i]);
        attributes[i].format = vk_format(render::kChunkStreamFormats[i]);
        attributes[i].offset = 0;
        if (attributes[i].format == VK_FORMAT_UNDEFINED) {
            std::fprintf(stderr, "chunk pipeline: stream %u has no Vulkan format\n", i);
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
    vertex_input.vertexBindingDescriptionCount = render::kChunkStreamCount;
    vertex_input.pVertexBindingDescriptions = bindings;
    vertex_input.vertexAttributeDescriptionCount = render::kChunkStreamCount;
    vertex_input.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    // The viewport and scissor are dynamic: the context knows the swapchain and
    // the pipeline does not, and a resize must not rebuild this.
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;

    // Front faces are CLOCKWISE: the mesher emits each quad's corners bottom-left
    // first and clockwise as the player sees it (mesh_builder_faces.cpp,
    // mesh_builder_cross.cpp), which is Godot's own winding, and Vulkan's
    // front-face test is in framebuffer space where that is clockwise.
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.depthClampEnable = VK_FALSE;
    raster.rasterizerDiscardEnable = VK_FALSE;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_BACK_BIT;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.depthBiasEnable = VK_FALSE;
    raster.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    // The scene pass's count, whatever the settings row asked for: a pipeline built for a
    // different count is invalid against the pass, which is why the context's count and the
    // pass's own are kept in one place.
    multisample.rasterizationSamples = context_->sample_count_flag();
    multisample.sampleShadingEnable = VK_FALSE;

    // Written like the engine's own pass: the world occludes itself, and a face
    // lying exactly on another (two stacked full blocks) resolves to the newer one.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depth.depthBoundsTestEnable = VK_FALSE;
    depth.stencilTestEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blend_attachment{};
    blend_attachment.blendEnable = VK_FALSE;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                                    | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.logicOpEnable = VK_FALSE;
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
        std::fprintf(stderr, "chunk pipeline: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

void ChunkPipeline::destroy() {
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

void ChunkPipeline::bind(VkCommandBuffer cmd) const {
    if (pipeline_ != VK_NULL_HANDLE) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    }
}

} // namespace vk1
