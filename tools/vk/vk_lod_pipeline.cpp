// V1's far-field pipeline; see vk_lod_pipeline.hpp for the contract.
//
// The vertex input state is BUILT from `render::kLodStream*` and not typed out
// again here, for the same reason the chunk pipeline builds its own from
// `kChunkStream*`: the seam's table is the authority the mesh side writes into, and
// a second copy of it drifts the first time a stream changes.
//
// Three of the pipeline's states are decisions from the engine's shader rather than
// defaults, and each carries its reason at the flag (culling off, depth write on).

#include "tools/vk/vk_lod_pipeline.hpp"

#include "render/render_device.hpp"
#include "tools/vk/vk_context.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {

namespace {

namespace render = VoxelEngine::render;

// The far field's surface is four streams as well, but they are NOT the chunk
// ones -- a different stride, a different meaning and no indices -- so the two
// pipelines are two vertex input states and cannot share a shader.
static_assert(render::kLodStreamCount == 4, "the far-field pipeline describes four streams");

// `AttributeFormat` -> `VkFormat`, over the formats the LOD surface actually uses.
// The chunk pipeline's table is not reused: it has no float2 and no float4, and
// adding them there would advertise formats that pipeline cannot consume.
VkFormat vk_format(render::AttributeFormat format) {
    switch (format) {
        case render::AttributeFormat::kFloat32x3:
            return VK_FORMAT_R32G32B32_SFLOAT;
        case render::AttributeFormat::kFloat32x4:
            return VK_FORMAT_R32G32B32A32_SFLOAT;
        case render::AttributeFormat::kFloat32x2:
            return VK_FORMAT_R32G32_SFLOAT;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

// `AttributeUsage` -> the shader's `location`, in the far field's own order:
// position, colour (the baked face constant and the biome blend weight), uv (world
// block coordinates) and uv2 (texture layer, and the water flag beside it).
uint32_t attribute_location(render::AttributeUsage usage) {
    switch (usage) {
        case render::AttributeUsage::kPosition:
            return 0;
        case render::AttributeUsage::kColor:
            return 1;
        case render::AttributeUsage::kUv:
            return 2;
        case render::AttributeUsage::kUv2:
            return 3;
        default:
            return 4;
    }
}

// A SPIR-V blob from disk. SConstruct writes these beside the binary with the
// SDK's glslc, so a missing one is a build problem rather than a runtime one: name
// the file and stop instead of creating a module out of garbage.
VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "lod pipeline: cannot open shader %s\n", path.c_str());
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
        std::fprintf(stderr, "lod pipeline: shader %s is unreadable or not SPIR-V\n",
                     path.c_str());
        return VK_NULL_HANDLE;
    }

    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "lod pipeline: vkCreateShaderModule failed for %s\n",
                     path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace

bool LodPipeline::create(Context& context, VkDescriptorSetLayout texture_layout,
                         const char* shader_dir) {
    context_ = &context;
    texture_layout_ = texture_layout;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "bin/vk";
    const VkDevice device = context.device();

    // Set 0 is the texture array the far field samples, the same set the chunk
    // pipeline binds. The push constant is the shared 88-byte block
    // (vk_lod_pipeline.hpp has the offset table): the matrix is the vertex stage's,
    // the clip and the fog are the fragment stage's, and the device pushes them in
    // one call, so the range is declared for both stages at once.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    push.offset = 0;
    push.size = kLodPushBytes;

    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = texture_layout != VK_NULL_HANDLE ? 1 : 0;
    layout_info.pSetLayouts = &texture_layout;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "lod pipeline: vkCreatePipelineLayout failed\n");
        return false;
    }
    return build_pipeline(context.scene_pass());
}

void LodPipeline::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE) {
        return;
    }
    if (stamp_.matches(pass, generation)) {
        return;
    }
    vkDestroyPipeline(context_->device(), pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (build_pipeline(pass)) {
        detail::report_scene_pass_rebuild("far field");
    }
}

bool LodPipeline::build_pipeline(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert = load_shader(device, shader_dir_ + "/lod.vert.spv");
    const VkShaderModule frag = load_shader(device, shader_dir_ + "/lod.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    VkVertexInputBindingDescription bindings[render::kLodStreamCount]{};
    VkVertexInputAttributeDescription attributes[render::kLodStreamCount]{};
    for (uint32_t i = 0; i < render::kLodStreamCount; ++i) {
        bindings[i].binding = i;
        bindings[i].stride = render::kLodStreamStrides[i];
        bindings[i].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        attributes[i].binding = i;
        attributes[i].location = attribute_location(render::kLodStreamUsages[i]);
        attributes[i].format = vk_format(render::kLodStreamFormats[i]);
        attributes[i].offset = 0;
        if (attributes[i].format == VK_FORMAT_UNDEFINED) {
            std::fprintf(stderr, "lod pipeline: stream %u has no Vulkan format\n", i);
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
    vertex_input.vertexBindingDescriptionCount = render::kLodStreamCount;
    vertex_input.pVertexBindingDescriptions = bindings;
    vertex_input.vertexAttributeDescriptionCount = render::kLodStreamCount;
    vertex_input.pVertexAttributeDescriptions = attributes;

    // No index buffer: the far field's quads are already triangle soup (six vertices
    // each), because a merged level is one pass over its tiles and there is no vertex
    // sharing worth an index buffer at this cell size.
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    // Dynamic viewport and scissor, as the chunk pipeline has them: the context knows
    // the swapchain and this pipeline does not, so a resize must not rebuild it.
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;

    // CULLING OFF, and this one is not a preference. The far field is a height field
    // of cells, and a cell whose four corner heights form a saddle is not planar:
    // split along a diagonal, one of its two triangles can tilt past the viewer and,
    // with back faces culled, vanish -- which reads as seeing the terrain behind
    // through a hole in the terrain in front, exactly on the steep cells. Both sides
    // are drawn and depth decides, which is what a height field wants anyway. The
    // original material says the same (`cull_disabled` in
    // assets/shaders/lod_grid.gdshader).
    //
    // The winding is left clockwise like the chunk pipeline's, and with culling off it
    // does not matter: nothing here is tested against the front-face rule.
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.depthClampEnable = VK_FALSE;
    raster.rasterizerDiscardEnable = VK_FALSE;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.depthBiasEnable = VK_FALSE;
    raster.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    // The scene pass's count, so the horizon the far field draws is antialiased with the
    // terrain beside it rather than beside a stair-stepped edge.
    multisample.rasterizationSamples = context_->sample_count_flag();
    multisample.sampleShadingEnable = VK_FALSE;

    // Depth test AND depth write. The far field is opaque, and it has to write depth:
    // one merged mesh per spacing level means there is no per-instance painter's sort
    // left to order its triangles, so a ridge drawn after the ridge in front of it
    // shows through it unless depth decides. The engine's material asks for the same
    // thing with `depth_draw_always` and by never writing ALPHA.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depth.depthBoundsTestEnable = VK_FALSE;
    depth.stencilTestEnable = VK_FALSE;

    // Opaque: the far field's liquid is mixed into the albedo rather than blended, so
    // it keeps the opaque pass and its early-Z.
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
        std::fprintf(stderr, "lod pipeline: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

void LodPipeline::destroy() {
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

void LodPipeline::bind(VkCommandBuffer cmd) const {
    if (pipeline_ != VK_NULL_HANDLE) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    }
}

} // namespace vk1
