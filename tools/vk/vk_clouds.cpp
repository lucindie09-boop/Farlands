// The cloud pass. See vk_clouds.hpp for what is the game's and what is V1's.

#include "tools/vk/vk_clouds.hpp"

#include "godot_bindings/cloud_layer_internal.hpp"
#include "render/cloud_mesh.hpp"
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

} // namespace

bool CloudPass::upload_mesh(const std::vector<uint8_t>& mask) {
    farlands::render::clouds::Mesh mesh = farlands::render::clouds::build_mesh(
        mask, kCloudMaskSize, kCloudCellSize, kCloudThickness);
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        std::fprintf(stderr, "clouds: the mask made no geometry\n");
        return false;
    }
    wall_quads_ = mesh.walls;
    index_count_ = static_cast<uint32_t>(mesh.indices.size());
    // Host-visible and mapped once: the volume is built once and read every frame, and
    // a few thousand quads do not earn a device-local copy and a staging submit.
    const auto make = [this](VkDeviceSize bytes, VkBufferUsageFlags usage, VkBuffer& buffer,
                             VmaAllocation& allocation, const void* data) {
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = bytes;
        info.usage = usage;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VmaAllocationCreateInfo allocation_info{};
        allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
        allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
        if (vmaCreateBuffer(context_->allocator(), &info, &allocation_info, &buffer, &allocation,
                            nullptr) != VK_SUCCESS) {
            return false;
        }
        void* mapped = nullptr;
        if (vmaMapMemory(context_->allocator(), allocation, &mapped) != VK_SUCCESS) {
            return false;
        }
        std::memcpy(mapped, data, static_cast<size_t>(bytes));
        vmaUnmapMemory(context_->allocator(), allocation);
        return true;
    };
    const bool vertices_ok =
        make(static_cast<VkDeviceSize>(mesh.vertices.size() *
                                      sizeof(farlands::render::clouds::Vertex)),
             VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertex_buffer_, vertex_allocation_,
             mesh.vertices.data());
    const bool indices_ok = make(static_cast<VkDeviceSize>(mesh.indices.size() *
                                                           sizeof(uint32_t)),
                                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT, index_buffer_,
                                 index_allocation_, mesh.indices.data());
    std::printf("[v1] clouds: %d covered, %d quads (%d walls), %zu vertices\n", covered_texels_,
                mesh.quads, mesh.walls, mesh.vertices.size());
    std::fflush(stdout);
    return vertices_ok && indices_ok;
}

bool CloudPass::create(Context& context, const char* shader_dir) {
    context_ = &context;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "bin/vk";
    const VkDevice device = context.device();

    int32_t covered = 0;
    const std::vector<uint8_t> mask = build_mask(covered);
    if (static_cast<int32_t>(mask.size()) != kCloudMaskSize * kCloudMaskSize) {
        std::fprintf(stderr, "clouds: the mask came back the wrong size\n");
        return false;
    }
    covered_texels_ = covered;
    // The same number the game's generation thread reports: how much of the tile is
    // cloud. A zero here is an empty sky, not a broken pass.
    std::printf("[v1] clouds: %d of %d texels covered at %d px, height %.0f, span %.0f\n",
                covered, kCloudMaskSize * kCloudMaskSize, kCloudMaskSize,
                static_cast<double>(kCloudHeight),
                static_cast<double>(CloudLayerDetail::kCloudSpan));
    std::fflush(stdout);
    if (!upload_mesh(mask)) {
        return false;
    }

    // 64 (matrix) + 16 (origin and half size) + 16 (colour and opacity) + 16 (wind and
    // the eye). The mask is geometry now, so the pass has no descriptor set.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    push.offset = 0;
    push.size = 112;
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreatePipelineLayout failed\n");
        return false;
    }
    return build_pipeline(context.scene_pass());
}

void CloudPass::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE) {
        return;
    }
    if (stamp_.matches(pass, generation)) {
        return;
    }
    // Only the pipeline names a pass; the mask, its buffers and the layout do not, so they are
    // left exactly as they are.
    vkDestroyPipeline(context_->device(), pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (build_pipeline(pass)) {
        detail::report_scene_pass_rebuild("clouds");
    }
}

bool CloudPass::build_pipeline(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert = load_shader(device, shader_dir_ + "/clouds.vert.spv");
    const VkShaderModule frag = load_shader(device, shader_dir_ + "/clouds.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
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

    // The vertex the ported mesh writes: position, normal, the game's two colour channels.
    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(farlands::render::clouds::Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
    attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12};
    attributes[2] = {2, 0, VK_FORMAT_R32_SFLOAT, 24};
    attributes[3] = {3, 0, VK_FORMAT_R32_SFLOAT, 28};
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
    raster.cullMode = VK_CULL_MODE_NONE;  // the game's `cull_disabled`
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    // The scene pass's count. The sheet's rim is a long thin edge, which is the shape MSAA is
    // for; blending with the pass's coverage keeps its alpha reading the same.
    multisample.rasterizationSamples = context_->sample_count_flag();
    // The game's cloud material is `depth_draw_never`: the shell is tested against the
    // world already drawn but writes nothing, so a mountain behind it still wins.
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
    info.renderPass = pass;
    const VkResult result =
        vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "clouds: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

void CloudPass::update_environment(const FrameEnvironment& environment) {
    sun_elevation_ = environment.sun_direction[1];
}

void CloudPass::draw(VkCommandBuffer cmd, const float view_projection[16], float eye_x, float eye_y,
                     float eye_z, float seconds) {
    if (pipeline_ == VK_NULL_HANDLE || cloud_layers_ <= 0 || index_count_ == 0) {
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
        float origin[4];   // xyz tile origin (y = layer height), w half size
        float params[4];   // xyz colour (night black to day white), w opacity
        float motion[4];   // x the wind offset in blocks, yzw the eye
    } push{};
    std::memcpy(push.view_projection, view_projection, sizeof(push.view_projection));
    // Snapped to the game's 3,072-block tile grid: the volume's own span is one tile, so
    // the geometry is the same field from wherever the camera looks.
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
    push.motion[1] = eye_x;
    push.motion[2] = eye_y;
    push.motion[3] = eye_z;

    VkDeviceSize offset = 0;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertex_buffer_, &offset);
    vkCmdBindIndexBuffer(cmd, index_buffer_, 0, VK_INDEX_TYPE_UINT32);
    // Every layer is the same shell at its own height: the game draws a stack of them and
    // the Lighting page's count and spacing decide how many and how far apart.
    for (int32_t layer = 0; layer < cloud_layers_; ++layer) {
        push.origin[1] = kCloudHeight + cloud_layer_spacing_ * static_cast<float>(layer);
        vkCmdPushConstants(cmd, layout_,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           static_cast<uint32_t>(sizeof(push)), &push);
        vkCmdDrawIndexed(cmd, index_count_, 1, 0, 0, 0);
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
    if (vertex_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), vertex_buffer_, vertex_allocation_);
        vertex_buffer_ = VK_NULL_HANDLE;
        vertex_allocation_ = VK_NULL_HANDLE;
    }
    if (index_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), index_buffer_, index_allocation_);
        index_buffer_ = VK_NULL_HANDLE;
        index_allocation_ = VK_NULL_HANDLE;
    }
    index_count_ = 0;
    context_ = nullptr;
}

} // namespace detail
} // namespace vk1
