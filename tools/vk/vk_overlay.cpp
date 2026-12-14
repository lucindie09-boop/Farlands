// The overlay's Vulkan side: one pipeline, one host-visible vertex buffer rebuilt each
// frame, and the two draws that put the selected block's outline and the reticle on
// top of the world.
//
// The geometry is not this file's: see vk_overlay.hpp for where the box and the
// crosshair come from. Binding the game's own builders here is what makes the outline
// of a slab thin and the outline of a full block a cube without a second rule.

#include "tools/vk/vk_overlay.hpp"

#include "core/mining_progress.hpp"
#include "render/block_outline_mesh.hpp"
#include "render/crosshair_shape.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_overlay_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>

namespace vk1 {
namespace {

// The unit cell's six faces, which the fill row tints. The outline's own mesh is the
// edges only, so a fill needs its own triangles: two per face, 36 vertices.
constexpr float kFillFacePositions[] = {
    0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f,  1.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f,  1.0f, 1.0f, 0.0f,  1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f,  1.0f, 0.0f, 1.0f,  1.0f, 1.0f, 1.0f,
    0.0f, 0.0f, 1.0f,  1.0f, 1.0f, 1.0f,  0.0f, 1.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f,  0.0f, 1.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 1.0f,  0.0f, 1.0f, 0.0f,
    1.0f, 0.0f, 0.0f,  1.0f, 1.0f, 0.0f,  1.0f, 1.0f, 1.0f,
    1.0f, 0.0f, 0.0f,  1.0f, 1.0f, 1.0f,  1.0f, 0.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  1.0f, 0.0f, 0.0f,  1.0f, 0.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  1.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f,
    0.0f, 1.0f, 0.0f,  0.0f, 1.0f, 1.0f,  1.0f, 1.0f, 1.0f,
    0.0f, 1.0f, 0.0f,  1.0f, 1.0f, 1.0f,  1.0f, 1.0f, 0.0f,
};

VkShaderModule load_shader(VkDevice device, const std::string& path) {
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

} // namespace

bool Overlay::create(Context& context, const char* shader_dir) {
    context_ = &context;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "bin/vk";
    const VkDevice device = context.device();

    // The same 64-byte matrix push constant the chunk pipeline takes: the driver
    // already builds one view-projection per frame, and a second uniform mechanism for
    // two boxes would be a second thing to keep in step.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = 64;

    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 0;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vkCreatePipelineLayout failed\n");
        return false;
    }
    if (!build_pipelines(context.scene_pass())) {
        return false;
    }

    // The unit cube, once: the game's own outline builder decides its geometry. The fill's
    // six faces are a unit cube of triangles, which no builder in the tree owns.
    const VoxelEngine::OutlineMeshData cube =
        VoxelEngine::build_outline_mesh({{0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f}},
                                        settings_.outline_thickness);
    built_outline_thickness_ = settings_.outline_thickness;
    cube_positions_ = cube.verts;
    cube_indices_ = cube.indices;
    if (cube_positions_.empty() || cube_indices_.empty()) {
        std::fprintf(stderr, "overlay: the block outline came out empty\n");
        return false;
    }
    fill_positions_.assign(std::begin(kFillFacePositions), std::end(kFillFacePositions));
    fill_indices_.resize(fill_positions_.size() / 3);
    for (size_t i = 0; i < fill_indices_.size(); ++i) {
        fill_indices_[i] = static_cast<uint32_t>(i);
    }

    // The break's ten stages, from the game's own crack pictures. A picture that is not
    // on disk leaves its stage empty and says so; the outline above still works.
    const int32_t crack_stages = overlay_crack::load(crack_positions_, crack_indices_);
    std::printf("[v1] overlay: %d of %d crack stages from assets/textures/animated\n",
                crack_stages, VoxelEngine::kBreakStages);
    std::fflush(stdout);
    return true;
}

void Overlay::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE) {
        return;
    }
    if (stamp_.matches(pass, generation)) {
        return;
    }
    // Both of this class's pipelines name the pass; the geometry, the buffer and the layout do
    // not, so the two objects are all that is rebuilt.
    const VkDevice device = context_->device();
    vkDestroyPipeline(device, pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (solid_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, solid_pipeline_, nullptr);
        solid_pipeline_ = VK_NULL_HANDLE;
    }
    if (build_pipelines(pass)) {
        detail::report_scene_pass_rebuild("overlay");
    }
}

bool Overlay::build_pipelines(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert = load_shader(device, shader_dir_ + "/overlay.vert.spv");
    const VkShaderModule frag = load_shader(device, shader_dir_ + "/overlay.frag.spv");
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
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS || solid_result != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vkCreateGraphicsPipelines failed (%d, %d)\n",
                     static_cast<int>(result), static_cast<int>(solid_result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

void Overlay::add_box_outline(const farlands::Vec3& min, const farlands::Vec3& max,
                              const float colour[3], float thickness) {
    const float t = thickness > 0.0f ? thickness : 0.02f;
    // The vertex is position xyz then colour rgba, the format the pipeline reads.
    const auto push = [this, colour](const farlands::Vec3& p) {
        verts_.push_back(p.x);
        verts_.push_back(p.y);
        verts_.push_back(p.z);
        verts_.push_back(colour[0]);
        verts_.push_back(colour[1]);
        verts_.push_back(colour[2]);
        verts_.push_back(1.0f);
    };
    // One quad as two triangles, in the same vertex format `add_triangle` writes.
    const auto quad = [this, &push](const farlands::Vec3& a, const farlands::Vec3& b,
                                    const farlands::Vec3& c, const farlands::Vec3& d) {
        const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
        push(a);
        push(b);
        push(c);
        push(d);
        indices_.push_back(base);
        indices_.push_back(base + 1);
        indices_.push_back(base + 2);
        indices_.push_back(base);
        indices_.push_back(base + 2);
        indices_.push_back(base + 3);
    };
    // The eight corners, then the twelve edges. An edge along one axis is drawn as two quads in
    // the two planes that contain it, so a box seen from any side has a line on it.
    const float xs[2] = {min.x, max.x};
    const float ys[2] = {min.y, max.y};
    const float zs[2] = {min.z, max.z};
    for (int32_t i = 0; i < 2; ++i) {
        for (int32_t j = 0; j < 2; ++j) {
            // Along x: at (y = ys[i], z = zs[j]).
            quad(farlands::Vec3{min.x, ys[i] - t, zs[j] - t},
                 farlands::Vec3{max.x, ys[i] - t, zs[j] - t},
                 farlands::Vec3{max.x, ys[i] + t, zs[j] + t},
                 farlands::Vec3{min.x, ys[i] + t, zs[j] + t});
            // Along y: at (x = xs[i], z = zs[j]).
            quad(farlands::Vec3{xs[i] - t, min.y, zs[j] - t},
                 farlands::Vec3{xs[i] - t, max.y, zs[j] - t},
                 farlands::Vec3{xs[i] + t, max.y, zs[j] + t},
                 farlands::Vec3{xs[i] + t, min.y, zs[j] + t});
            // Along z: at (x = xs[i], y = ys[j]).
            quad(farlands::Vec3{xs[i] - t, ys[j] - t, min.z},
                 farlands::Vec3{xs[i] - t, ys[j] - t, max.z},
                 farlands::Vec3{xs[i] + t, ys[j] + t, max.z},
                 farlands::Vec3{xs[i] + t, ys[j] + t, min.z});
        }
    }
}

void Overlay::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_, allocation_);
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
        capacity_ = 0;
    }
    if (pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (solid_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, solid_pipeline_, nullptr);
        solid_pipeline_ = VK_NULL_HANDLE;
    }
    if (layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, layout_, nullptr);
        layout_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

bool Overlay::ensure_capacity(VkDeviceSize bytes) {
    if (buffer_ != VK_NULL_HANDLE && capacity_ >= bytes) {
        return true;
    }
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_, allocation_);
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
    }
    // Rounded up so a reticle that moves by a pixel does not reallocate the buffer.
    const VkDeviceSize size = (bytes + 4095) & ~VkDeviceSize(4095);

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context_->allocator(), &buffer_info, &allocation_info, &buffer_,
                        &allocation_, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vmaCreateBuffer(%llu) failed\n",
                     static_cast<unsigned long long>(size));
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
        return false;
    }
    capacity_ = size;
    return true;
}

void Overlay::record(VkCommandBuffer cmd, const float view_projection[16]) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE || cmd == VK_NULL_HANDLE) {
        return;
    }
    if (verts_.empty()) {
        return;
    }
    const VkDeviceSize vertex_bytes = static_cast<VkDeviceSize>(verts_.size() * sizeof(float));
    const VkDeviceSize index_bytes = static_cast<VkDeviceSize>(indices_.size() * sizeof(uint32_t));
    if (!ensure_capacity(vertex_bytes + index_bytes)) {
        return;
    }

    // One frame in flight, and `begin_frame` waited on that frame's fence: nothing is
    // reading this buffer while it is rewritten here.
    void* mapped = nullptr;
    if (vmaMapMemory(context_->allocator(), allocation_, &mapped) != VK_SUCCESS || mapped == nullptr) {
        return;
    }
    std::memcpy(mapped, verts_.data(), static_cast<size_t>(vertex_bytes));
    if (index_bytes > 0) {
        std::memcpy(static_cast<char*>(mapped) + vertex_bytes, indices_.data(),
                    static_cast<size_t>(index_bytes));
    }
    // The allocation is host-visible but not promised coherent: a frame the GPU reads before the
    // writes have reached memory is a frame of old triangles.
    vmaFlushAllocation(context_->allocator(), allocation_, 0, VK_WHOLE_SIZE);
    vmaUnmapMemory(context_->allocator(), allocation_);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &buffer_, &offset);

    if (!indices_.empty()) {
        vkCmdBindIndexBuffer(cmd, buffer_, vertex_bytes, VK_INDEX_TYPE_UINT32);
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, view_projection);
        // Three runs: the marks before the solids, the solids themselves (which write depth),
        // and the marks after them.
        const uint32_t solid_end = solid_first_ + solid_count_;
        const auto draw_run = [&](VkPipeline pipeline, uint32_t first, uint32_t count) {
            if (count == 0) return;
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            vkCmdDrawIndexed(cmd, count, 1, first, 0, 0);
        };
        draw_run(pipeline_, 0, solid_first_);
        draw_run(solid_pipeline_, solid_first_, solid_count_);
        draw_run(pipeline_, solid_end, static_cast<uint32_t>(indices_.size()) - solid_end);
    }
    if (crosshair_count_ > 0) {
        // Already in clip space: the identity, so the shader's multiply is a no-op.
        static const float kIdentity[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                            0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, kIdentity);
        vkCmdDraw(cmd, crosshair_count_, 1, crosshair_first_, 0);
    }

    // The next frame starts from an empty list; what was added here is drawn once.
    verts_.clear();
    indices_.clear();
    crosshair_first_ = 0;
    crosshair_count_ = 0;
    solid_first_ = 0;
    solid_count_ = 0;
}

} // namespace vk1
