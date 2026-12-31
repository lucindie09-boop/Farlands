// The cloud pass. See vk_clouds.hpp for what is ported and what is V1's.

#include "src/client/render/vk_clouds.hpp"

#include "render/cloud_layer_generation.hpp"
#include "render/cloud_mesh.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_environment.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// An upper layer's mask: its own seed and a threshold picked to cover
// kCoverageScale[index] of the base
// layer's texels, so the layers thin out as they rise. `covered` reports how many
// texels are cloud.
farlands::render::clouds::Mesh build_layer_mesh(int32_t index, int32_t base_count,
                                                int32_t& covered) {
    std::vector<float> values = CloudLayerDetail::cloud_values(
        CloudLayerDetail::kNoiseSeed +
        static_cast<int64_t>(CloudLayerDetail::kLayerSeedStep) * index);
    const int64_t target = static_cast<int64_t>(
        std::lround(static_cast<double>(base_count) *
                    CloudLayerDetail::kCoverageScale[index]));
    const double threshold = CloudLayerDetail::threshold_for_count(values, target);
    const std::vector<uint8_t> mask =
        CloudLayerDetail::generate_mask(values, threshold);
    covered = CloudLayerDetail::count_above(values, threshold);
    return farlands::render::clouds::build_mesh(mask, kCloudMaskSize, kCloudCellSize,
                                                kCloudThickness);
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

bool CloudPass::upload_mesh(const farlands::render::clouds::Mesh& mesh,
                            LayerBuffers& layer) {
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        std::fprintf(stderr, "clouds: the mask made no geometry\n");
        return false;
    }
    layer.index_count = static_cast<uint32_t>(mesh.indices.size());
    layer.walls = mesh.walls;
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
             VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, layer.vertex_buffer,
             layer.vertex_allocation, mesh.vertices.data());
    const bool indices_ok = make(static_cast<VkDeviceSize>(mesh.indices.size() *
                                                           sizeof(uint32_t)),
                                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT, layer.index_buffer,
                                 layer.index_allocation, mesh.indices.data());
    return vertices_ok && indices_ok;
}

bool CloudPass::create(Context& context, const char* shader_dir) {
    context_ = &context;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "build/vk";
    const VkDevice device = context.device();

    // The layer generation, done up front: a mask and a greedy
    // mesh per layer. The base layer's cover count feeds the upper layers'
    // thresholds, so it is counted first.
    const std::vector<float> base_values =
        CloudLayerDetail::cloud_values(CloudLayerDetail::kNoiseSeed);
    const int32_t base_count = CloudLayerDetail::count_above(
        base_values, CloudLayerDetail::kCloudThreshold);
    covered_texels_ = 0;
    wall_quads_ = 0;
    for (int32_t layer = 0; layer < CloudLayerDetail::kLayerCount; ++layer) {
        int32_t covered = 0;
        farlands::render::clouds::Mesh mesh;
        if (layer == 0) {
            const std::vector<uint8_t> mask = CloudLayerDetail::generate_mask(
                base_values, CloudLayerDetail::kCloudThreshold);
            covered = base_count;
            mesh = farlands::render::clouds::build_mesh(mask, kCloudMaskSize,
                                                        kCloudCellSize, kCloudThickness);
        } else {
            mesh = build_layer_mesh(layer, base_count, covered);
        }
        layers_[layer].covered = covered;
        covered_texels_ += covered;
        if (!upload_mesh(mesh, layers_[layer])) {
            return false;
        }
        wall_quads_ += layers_[layer].walls;
        std::printf("[v1] clouds: layer %d, %d of %d texels covered, %u indices\n", layer,
                    covered, kCloudMaskSize * kCloudMaskSize, layers_[layer].index_count);
        std::fflush(stdout);
    }
    // The same number the layer generator reports: how much of the tile is
    // cloud. A zero here is an empty sky, not a broken pass.
    std::printf("[v1] clouds: %d covered texels at %d px, height %.0f, span %.0f\n",
                covered_texels_, kCloudMaskSize, static_cast<double>(kCloudHeight),
                static_cast<double>(CloudLayerDetail::kCloudSpan));
    std::fflush(stdout);

    // 64 (matrix) + 16 (origin and half size) + 16 (colour and opacity) + 16 (wind and
    // the eye) + 16 (horizon colour). The mask is geometry now, so
    // the pass has no descriptor set.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    push.offset = 0;
    push.size = 128;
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
    vkDestroyPipeline(context_->device(), depth_pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    depth_pipeline_ = VK_NULL_HANDLE;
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

    // The vertex the ported mesh writes: position, normal, the two colour channels.
    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(farlands::render::clouds::Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    // Three attributes: position, normal, shade. The struct's fourth float (the wall flag) is
    // still part of the stride but not consumed by this shader, and naming it here would be
    // the layer's "attribute at location 3 not consumed by vertex shader".
    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
    attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12};
    attributes[2] = {2, 0, VK_FORMAT_R32_SFLOAT, 24};
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 3;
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
    raster.cullMode = VK_CULL_MODE_NONE;  // `cull_disabled`
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    // The scene pass's count. The sheet's rim is a long thin edge, which is the shape MSAA is
    // for; blending with the pass's coverage keeps its alpha reading the same.
    multisample.rasterizationSamples = context_->sample_count_flag();
    // Two pipelines share this state: a depth-only one that writes each layer's nearest
    // depth, then the colour one, which tests against it without writing. Both run the same
    // shaders, so their discards and depths match.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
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
    blend_attachment.colorWriteMask = 0;
    VkResult result = vkCreateGraphicsPipelines(device, context_->pipeline_cache(), 1, &info,
                                                nullptr, &depth_pipeline_);
    if (result == VK_SUCCESS) {
        blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                                        | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        depth.depthWriteEnable = VK_FALSE;
        result = vkCreateGraphicsPipelines(device, context_->pipeline_cache(), 1, &info,
                                           nullptr, &pipeline_);
    }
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
    // daylight.y is the cycle's sun elevation -- 1.0 while the cycle is disabled,
    // which matches the fallback in `update_cloud_color`.
    sun_elevation_ = environment.daylight[1];
    // The sky's horizon colour is what the distance fade blends the deck into.
    horizon_color_[0] = environment.horizon_color[0];
    horizon_color_[1] = environment.horizon_color[1];
    horizon_color_[2] = environment.horizon_color[2];
}

void CloudPass::draw(VkCommandBuffer cmd, const float view_projection[16], float eye_x, float eye_y,
                     float eye_z, float seconds) {
    if (pipeline_ == VK_NULL_HANDLE || depth_pipeline_ == VK_NULL_HANDLE ||
        cloud_layers_ <= 0) {
        return;
    }
    // The colour rule: the night colour lerped toward the day colour by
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
        float sky[4];      // rgb horizon colour
    } push{};
    std::memcpy(push.view_projection, view_projection, sizeof(push.view_projection));
    // `place_cloud_tile`: snap the tile grid around the player -- round,
    // not truncate, so the volume stays centred on them -- with the wind folded
    // into the x snap so the drift wraps seamlessly at each tile. The shader adds
    // the wind to the vertices, so the CPU side carries only the snapped base.
    const float tile = static_cast<float>(CloudLayerDetail::kCloudTile);
    // `_process` accumulation, not seconds*speed: the offset starts at
    // zero on the first drawn frame and wraps at the tile, so a pinned clock
    // freezes the drift the way a frozen delta does.
    if (last_seconds_ < 0.0) {
        last_seconds_ = seconds;
    } else {
        const double dt = static_cast<double>(seconds) - last_seconds_;
        if (dt > 0.0) {
            wind_offset_ = std::fmod(
                wind_offset_ + kWindSpeed * dt,
                static_cast<double>(CloudLayerDetail::kCloudTile));
        }
        last_seconds_ = static_cast<double>(seconds);
    }
    const float wind = static_cast<float>(wind_offset_);
    push.origin[0] = static_cast<float>(
        std::round((static_cast<double>(eye_x) - wind) / tile) * tile);
    push.origin[2] = static_cast<float>(
        std::round(static_cast<double>(eye_z) / tile) * tile);
    push.origin[3] = kCloudSize * 0.5f;
    push.params[0] = red;
    push.params[1] = green;
    push.params[2] = blue;
    // The wind offset the node carries: it moves the whole volume, so the mask drifts
    // over the world instead of the walls sliding with the player.
    push.motion[0] = wind;
    push.motion[1] = eye_x;
    push.motion[2] = eye_y;
    push.motion[3] = eye_z;
    push.sky[0] = horizon_color_[0];
    push.sky[1] = horizon_color_[1];
    push.sky[2] = horizon_color_[2];

    VkDeviceSize offset = 0;
    // Every layer is the same shell at its own height: the game draws a stack of them
    // and the Lighting page's count and spacing decide how many and how far apart.
    // Each has its own mask, mesh and opacity (kOpacity * kOpacityScale[index]).
    // Farthest layer from the eye first, so a nearer layer blends over the ones behind it
    // and its depth never rejects them.
    int32_t order[CloudLayerDetail::kLayerCount];
    for (int32_t i = 0; i < cloud_layers_; ++i) {
        order[i] = i;
    }
    const auto distance = [&](int32_t layer) {
        return std::fabs(kCloudHeight + cloud_layer_spacing_ * static_cast<float>(layer) +
                         kCloudThickness * 0.5f - eye_y);
    };
    std::sort(order, order + cloud_layers_,
              [&](int32_t a, int32_t b) { return distance(a) > distance(b); });
    for (int32_t i = 0; i < cloud_layers_; ++i) {
        const int32_t layer = order[i];
        const LayerBuffers& buffers = layers_[layer];
        if (buffers.index_count == 0) {
            continue;
        }
        push.origin[1] = kCloudHeight + cloud_layer_spacing_ * static_cast<float>(layer);
        push.params[3] = kCloudOpacity *
                         static_cast<float>(CloudLayerDetail::kOpacityScale[layer]);
        vkCmdBindVertexBuffers(cmd, 0, 1, &buffers.vertex_buffer, &offset);
        vkCmdBindIndexBuffer(cmd, buffers.index_buffer, 0, VK_INDEX_TYPE_UINT32);
        vkCmdPushConstants(cmd, layout_,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           static_cast<uint32_t>(sizeof(push)), &push);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depth_pipeline_);
        vkCmdDrawIndexed(cmd, buffers.index_count, 1, 0, 0, 0);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        vkCmdDrawIndexed(cmd, buffers.index_count, 1, 0, 0, 0);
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
    if (depth_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, depth_pipeline_, nullptr);
        depth_pipeline_ = VK_NULL_HANDLE;
    }
    if (layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, layout_, nullptr);
        layout_ = VK_NULL_HANDLE;
    }
    for (LayerBuffers& layer : layers_) {
        if (layer.vertex_buffer != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), layer.vertex_buffer,
                             layer.vertex_allocation);
            layer.vertex_buffer = VK_NULL_HANDLE;
            layer.vertex_allocation = VK_NULL_HANDLE;
        }
        if (layer.index_buffer != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), layer.index_buffer,
                             layer.index_allocation);
            layer.index_buffer = VK_NULL_HANDLE;
            layer.index_allocation = VK_NULL_HANDLE;
        }
        layer.index_count = 0;
    }
    context_ = nullptr;
}

} // namespace detail
} // namespace vk1
