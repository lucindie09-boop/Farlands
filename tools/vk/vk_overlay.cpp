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

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace vk1 {
namespace {

// Vertex format: position then colour, both float32x3, matching overlay.vert's two
// inputs. 24 bytes a vertex.
constexpr uint32_t kFloatsPerVertex = 6;

// The outline is drawn dark and slightly thicker than the game's thinnest setting.
// `build_outline_mesh` turns its argument into a half-extent of `thickness * 0.01`
// blocks, so 2.0 is a 2 cm edge -- visible at arm's length without covering the face
// it marks. The game's own setting of 0.1 would be a 1 mm edge, which no pixel at this
// window size would show.
constexpr float kOutlineThickness = 2.0f;
constexpr float kOutlineColour[3] = {0.05f, 0.05f, 0.05f};
// The crack is the same near-black as the outline, one shade lighter so a crack on a
// black block still reads as a mark rather than as a hole.
constexpr float kCrackColour[3] = {0.10f, 0.10f, 0.10f};

// The reticle, in the game's own units: 2 px arms, 5 px long, 2 px clear of the centre,
// with the top arm, and no dot. `shape_of` is the authority on what those numbers mean.
constexpr int32_t kCrosshairWidth = 2;
constexpr int32_t kCrosshairSegment = 5;
constexpr int32_t kCrosshairGap = 2;
constexpr float kCrosshairColour[3] = {0.95f, 0.95f, 0.95f};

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

void push_colour(std::vector<float>& out, float x, float y, float z, const float colour[3]) {
    out.push_back(x);
    out.push_back(y);
    out.push_back(z);
    out.push_back(colour[0]);
    out.push_back(colour[1]);
    out.push_back(colour[2]);
}

// One pixel rectangle from a crosshair span. The script draws a line of `thickness`
// pixels between two points; the pipeline draws triangles, so the line becomes the
// rectangle it covered: expanded by half the thickness on both sides.
void push_crosshair_quad(std::vector<float>& out, const VoxelEngine::CrosshairSpan& span,
                         int32_t thickness, VkExtent2D extent) {
    const float half = static_cast<float>(thickness) * 0.5f;
    const float x0 = static_cast<float>(std::min(span.x0, span.x1)) - half;
    const float x1 = static_cast<float>(std::max(span.x0, span.x1)) + half;
    const float y0 = static_cast<float>(std::min(span.y0, span.y1)) - half;
    const float y1 = static_cast<float>(std::max(span.y0, span.y1)) + half;
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);
    // Pixels to clip space, and the near plane: z 0 is the closest the depth range
    // goes, so the reticle is never behind anything.
    const auto clip_x = [w](float px) { return 2.0f * px / w - 1.0f; };
    const auto clip_y = [h](float py) { return 1.0f - 2.0f * py / h; };
    const float ax = clip_x(x0), bx = clip_x(x1), ay = clip_y(y0), by = clip_y(y1);
    push_colour(out, ax, ay, 0.0f, kCrosshairColour);
    push_colour(out, bx, ay, 0.0f, kCrosshairColour);
    push_colour(out, bx, by, 0.0f, kCrosshairColour);
    push_colour(out, ax, ay, 0.0f, kCrosshairColour);
    push_colour(out, bx, by, 0.0f, kCrosshairColour);
    push_colour(out, ax, by, 0.0f, kCrosshairColour);
}

} // namespace

bool Overlay::create(Context& context, const char* shader_dir) {
    context_ = &context;
    const VkDevice device = context.device();
    const std::string dir = shader_dir != nullptr ? shader_dir : "bin/vk";

    const VkShaderModule vert = load_shader(device, dir + "/overlay.vert.spv");
    const VkShaderModule frag = load_shader(device, dir + "/overlay.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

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
        vkDestroyShaderModule(device, vert, nullptr);
        vkDestroyShaderModule(device, frag, nullptr);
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
    attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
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
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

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
        std::fprintf(stderr, "overlay: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }

    // The unit cube, once: the game's own outline builder decides its geometry.
    const VoxelEngine::OutlineMeshData cube =
        VoxelEngine::build_outline_mesh({{0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f}}, kOutlineThickness);
    cube_positions_ = cube.verts;
    cube_indices_ = cube.indices;
    if (cube_positions_.empty() || cube_indices_.empty()) {
        std::fprintf(stderr, "overlay: the block outline came out empty\n");
        return false;
    }

    // The break's ten stages, from the game's own crack pictures. A picture that is not
    // on disk leaves its stage empty and says so; the outline above still works.
    const int32_t crack_stages = overlay_crack::load(crack_positions_, crack_indices_);
    std::printf("[v1] overlay: %d of %d crack stages from assets/textures/animated\n",
                crack_stages, VoxelEngine::kBreakStages);
    std::fflush(stdout);
    return true;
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

void Overlay::add_block_outline(float x, float y, float z) {
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    for (size_t i = 0; i + 2 < cube_positions_.size(); i += 3) {
        push_colour(verts_, cube_positions_[i] + x, cube_positions_[i + 1] + y,
                    cube_positions_[i + 2] + z, kOutlineColour);
    }
    for (const uint32_t index : cube_indices_) {
        indices_.push_back(base + index);
    }
}

void Overlay::add_break_crack(float x, float y, float z, int32_t stage) {
    if (stage < 0 || stage >= static_cast<int32_t>(crack_positions_.size())) {
        return;
    }
    const std::vector<float>& positions = crack_positions_[static_cast<size_t>(stage)];
    const std::vector<uint32_t>& indices = crack_indices_[static_cast<size_t>(stage)];
    if (positions.empty()) {
        return;
    }
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    for (size_t i = 0; i + 2 < positions.size(); i += 3) {
        push_colour(verts_, positions[i] + x, positions[i + 1] + y, positions[i + 2] + z,
                    kCrackColour);
    }
    for (const uint32_t index : indices) {
        indices_.push_back(base + index);
    }
}

void Overlay::add_triangle(const farlands::Vec3& a, const farlands::Vec3& b,
                           const farlands::Vec3& c, const float colour[3]) {
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    push_colour(verts_, a.x, a.y, a.z, colour);
    push_colour(verts_, b.x, b.y, b.z, colour);
    push_colour(verts_, c.x, c.y, c.z, colour);
    // Three corners each way: the pipeline culls nothing, so the winding is the file's own.
    indices_.push_back(base);
    indices_.push_back(base + 1);
    indices_.push_back(base + 2);
}

void Overlay::add_crosshair(VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0) {
        return;
    }
    const int32_t centre_x = static_cast<int32_t>(extent.width / 2);
    const int32_t centre_y = static_cast<int32_t>(extent.height / 2);
    const VoxelEngine::CrosshairShape shape =
        VoxelEngine::shape_of(centre_x, centre_y, true, kCrosshairWidth, kCrosshairSegment,
                              kCrosshairGap, true, false, 0, 0.0, 0.0, false);
    if (!shape.has_cross) {
        return;
    }
    crosshair_first_ = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    for (int32_t i = 0; i < shape.span_count; ++i) {
        push_crosshair_quad(verts_, shape.spans[i], shape.thickness, extent);
    }
    crosshair_count_ = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex) - crosshair_first_;
}

void Overlay::draw_frame(VkCommandBuffer cmd, const float view_projection[16], VkExtent2D extent,
                         bool has_block, float block_x, float block_y, float block_z,
                         bool breaking, int32_t break_stage) {
    if (has_block) {
        add_block_outline(block_x, block_y, block_z);
        // The crack goes inside the outline's box, on the same cell: one stage at a time,
        // which is one call here and one picture on screen.
        if (breaking) {
            add_break_crack(block_x, block_y, block_z, break_stage);
        }
    }
    add_crosshair(extent);
    record(cmd, view_projection);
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
    vmaUnmapMemory(context_->allocator(), allocation_);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &buffer_, &offset);

    if (!indices_.empty()) {
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, view_projection);
        vkCmdBindIndexBuffer(cmd, buffer_, vertex_bytes, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd, static_cast<uint32_t>(indices_.size()), 1, 0, 0, 0);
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
}

} // namespace vk1
