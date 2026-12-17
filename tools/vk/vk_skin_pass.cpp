// The textured body pass. See vk_skin_pass.hpp.

#include "tools/vk/vk_skin_pass.hpp"

#include "core/chunk_map.hpp"
#include "core/light_packing.hpp"
#include "mesh/mesh_builder_types.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_skin_pass_internal.hpp"
#include "tools/vk/vk_texture_mips.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {

namespace {

constexpr uint32_t kSkinSize = 64;
constexpr uint32_t kSkinMaxLayers = 16;

} // namespace

bool SkinPass::create(Context& context, const TextureArray& blocks, const char* shader_dir,
                      VkDescriptorSetLayout env_layout) {
    context_ = &context;
    env_layout_ = env_layout;
    blocks_ = &blocks;
    block_view_ = blocks.view();
    block_sampler_ = blocks.sampler();
    shader_dir_ = shader_dir != nullptr ? shader_dir : "bin/vk";
    const VkDevice device = context.device();

    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_NEAREST;
    sampler_info.minFilter = VK_FILTER_NEAREST;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(device, &sampler_info, nullptr, &skin_sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "skin pass: sampler failed\n");
        return false;
    }

    VkDescriptorSetLayoutBinding bindings[3]{};
    for (int i = 0; i < 2; ++i) {
        bindings[i].binding = static_cast<uint32_t>(i);
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    // The instanced path's per-body part matrices and light: a storage buffer the vertex stage
    // reads at `gl_InstanceIndex`. The non-instanced draws share the set and never touch it.
    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[2].descriptorCount = 1;
    bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 3;
    set_info.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &set_layout_) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorPoolSize pool_sizes[2]{};
    pool_sizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_sizes[0].descriptorCount = 2;
    pool_sizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    pool_sizes[1].descriptorCount = 1;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = pool_sizes;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &set_layout_;
    if (vkAllocateDescriptorSets(device, &allocate, &set_) != VK_SUCCESS) {
        return false;
    }

    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = 64;
    const VkDescriptorSetLayout set_layouts[2] = {set_layout_, env_layout_};
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = set_layouts;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        return false;
    }

    // One empty skin layer at the start, so the array and the set exist before a body asks.
    if (!build_skin_image()) return false;
    // A valid storage buffer before the instanced pipeline can name the set: one instance is
    // enough to keep the descriptor legal until the first crowd asks for more.
    if (!ensure_instance_capacity(sizeof(MobInstance))) return false;
    if (!build_pipeline(context.scene_pass())) return false;
    return build_instanced_pipeline(context.scene_pass());
}

void SkinPass::destroy() {
    if (context_ == nullptr) return;
    const VkDevice device = context_->device();
    destroy_instanced();
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_, allocation_);
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
        capacity_ = 0;
        mapped_ = nullptr;
    }
    if (skin_view_ != VK_NULL_HANDLE) vkDestroyImageView(device, skin_view_, nullptr);
    if (skin_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), skin_image_, skin_allocation_);
    }
    skin_view_ = VK_NULL_HANDLE;
    skin_image_ = VK_NULL_HANDLE;
    skin_allocation_ = VK_NULL_HANDLE;
    if (skin_sampler_ != VK_NULL_HANDLE) vkDestroySampler(device, skin_sampler_, nullptr);
    if (pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline_, nullptr);
    if (layout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, layout_, nullptr);
    if (set_layout_ != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
    if (pool_ != VK_NULL_HANDLE) vkDestroyDescriptorPool(device, pool_, nullptr);
    context_ = nullptr;
}

bool SkinPass::build_skin_image() {
    if (context_ == nullptr) return false;
    const VkDevice device = context_->device();
    if (skin_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, skin_view_, nullptr);
        skin_view_ = VK_NULL_HANDLE;
    }
    if (skin_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), skin_image_, skin_allocation_);
        skin_image_ = VK_NULL_HANDLE;
        skin_allocation_ = VK_NULL_HANDLE;
    }
    const uint32_t count = std::max<uint32_t>(1u, static_cast<uint32_t>(skins_.size()));
    const size_t layer_bytes = static_cast<size_t>(kSkinSize) * kSkinSize * 4u;
    std::vector<uint8_t> pixels(layer_bytes * count, 0);
    for (size_t i = 0; i < skins_.size(); ++i) {
        std::vector<uint8_t> layer;
        detail::fit_skin(skins_[i], layer);
        std::memcpy(pixels.data() + i * layer_bytes, layer.data(), layer_bytes);
    }
    ArrayFormat format;
    format.size = kSkinSize;
    format.count = count;
    format.compressed = false;
    format.mipmaps = false;
    if (!create_array_image(*context_, format, pixels, skin_image_, skin_allocation_,
                            skin_view_)) {
        std::fprintf(stderr, "skin pass: the skin array did not build\n");
        return false;
    }
    VkDescriptorImageInfo skin_info{};
    skin_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    skin_info.imageView = skin_view_;
    skin_info.sampler = skin_sampler_;
    VkDescriptorImageInfo block_info{};
    block_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    block_info.imageView = block_view_;
    block_info.sampler = block_sampler_;
    VkWriteDescriptorSet writes[2]{};
    for (int i = 0; i < 2; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = i == 0 ? &skin_info : &block_info;
    }
    vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
    return true;
}

int32_t SkinPass::register_skin(const farlands::skin::Image& image) {
    if (context_ == nullptr) return -1;
    if (skins_.size() >= kSkinMaxLayers) {
        return static_cast<int32_t>(kSkinMaxLayers - 1);
    }
    skins_.push_back(image);
    if (!build_skin_image()) return -1;
    std::printf("[v1] skin pass: %d body skins in the atlas\n",
                static_cast<int>(skins_.size()));
    std::fflush(stdout);
    return static_cast<int32_t>(skins_.size() - 1);
}

void SkinPass::begin() {
    vertices_.clear();
    instances_.resize(mob_meshes_.size());
    for (std::vector<MobInstance>& list : instances_) list.clear();
    // A `/texturepack` or compression reload replaces the array's image and sampler behind
    // the same set layout; the descriptor still names the destroyed ones until it is
    // rewritten, and sampling them is whatever the allocator reused the memory for --
    // white, invisible or the old picture, per run.
    if (blocks_ == nullptr) return;
    const VkImageView view = blocks_->view();
    const VkSampler sampler = blocks_->sampler();
    if (view == block_view_ && sampler == block_sampler_) return;
    block_view_ = view;
    block_sampler_ = sampler;
    VkDescriptorImageInfo info{};
    info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    info.imageView = block_view_;
    info.sampler = block_sampler_;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set_;
    write.dstBinding = 1;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(context_->device(), 1, &write, 0, nullptr);
}

bool SkinPass::build_pipeline(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert =
        detail::load_shader(device, std::string(shader_dir_) + "/skin.vert.spv");
    const VkShaderModule frag =
        detail::load_shader(device, std::string(shader_dir_) + "/skin.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[6]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, x)};
    attributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u)};
    attributes[2] = {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, r)};
    attributes[3] = {3, 0, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, layer)};
    attributes[4] = {4, 0, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, source)};
    attributes[5] = {5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, lr)};
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 6;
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
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = context_->sample_count_flag();
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blend_attachment{};
    blend_attachment.blendEnable = VK_FALSE;
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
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
        std::fprintf(stderr, "skin pass: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

void SkinPass::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr) return;
    if (pipeline_ == VK_NULL_HANDLE && instanced_pipeline_ == VK_NULL_HANDLE) return;
    if (stamp_.matches(pass, generation)) return;
    const VkDevice device = context_->device();
    if (pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline_, nullptr);
    if (instanced_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, instanced_pipeline_, nullptr);
    }
    pipeline_ = VK_NULL_HANDLE;
    instanced_pipeline_ = VK_NULL_HANDLE;
    if (build_pipeline(pass) && build_instanced_pipeline(pass)) {
        detail::report_scene_pass_rebuild("skin pass");
    }
}

bool SkinPass::ensure_capacity(VkDeviceSize bytes) {
    if (buffer_ != VK_NULL_HANDLE && capacity_ >= bytes) return true;
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_, allocation_);
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
        mapped_ = nullptr;
    }
    const VkDeviceSize size = (bytes + 4095) & ~VkDeviceSize(4095);
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    // Mapped once for the run: the pointer stays valid until the buffer is replaced, and the
    // frame writes into it directly. The allocation is still not promised coherent, so the
    // frame flushes the range it wrote (`SkinPass::draw`).
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                            VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo created{};
    if (vmaCreateBuffer(context_->allocator(), &buffer_info, &allocation_info, &buffer_, &allocation_,
                        &created) != VK_SUCCESS) {
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
        return false;
    }
    mapped_ = created.pMappedData;
    capacity_ = size;
    return true;
}

void SkinPass::draw(VkCommandBuffer cmd, const float view_projection[16], VkRenderPass pass,
                    VkDescriptorSet env_set) {
    if (context_ == nullptr || cmd == VK_NULL_HANDLE) {
        vertices_.clear();
        return;
    }
    bool has_instances = false;
    for (const std::vector<MobInstance>& list : instances_) {
        if (!list.empty()) {
            has_instances = true;
            break;
        }
    }
    if (vertices_.empty() && !has_instances) {
        vertices_.clear();
        return;
    }
    if (pipeline_ == VK_NULL_HANDLE || instanced_pipeline_ == VK_NULL_HANDLE ||
        !stamp_.matches(pass, context_->scene_pass_generation())) {
        const VkDevice device = context_->device();
        if (pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline_, nullptr);
        if (instanced_pipeline_ != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, instanced_pipeline_, nullptr);
        }
        pipeline_ = VK_NULL_HANDLE;
        instanced_pipeline_ = VK_NULL_HANDLE;
        if (!build_pipeline(pass) || !build_instanced_pipeline(pass)) {
            vertices_.clear();
            return;
        }
    }
    VkViewport vp{};
    vp.width = static_cast<float>(context_->extent().width);
    vp.height = static_cast<float>(context_->extent().height);
    vp.maxDepth = 1.0f;
    VkRect2D scissor{};
    scissor.extent = context_->extent();
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    const VkDescriptorSet sets[2] = {set_, env_set};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 2, sets, 0, nullptr);
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, view_projection);
    if (!vertices_.empty()) {
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(vertices_.size() * sizeof(Vertex));
        if (ensure_capacity(bytes)) {
            // Written straight into the buffer that stays mapped (`ensure_capacity`), with only
            // the written range flushed: the whole-buffer flush this used to do invalidated every
            // byte the pass had ever staged, every frame.
            void* mapped = mapped_;
            bool unmap = false;
            if (mapped == nullptr &&
                vmaMapMemory(context_->allocator(), allocation_, &mapped) == VK_SUCCESS) {
                unmap = true;
            }
            if (mapped != nullptr) {
                std::memcpy(mapped, vertices_.data(), static_cast<size_t>(bytes));
                vmaFlushAllocation(context_->allocator(), allocation_, 0, bytes);
                if (unmap) vmaUnmapMemory(context_->allocator(), allocation_);
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
                const VkDeviceSize offset = 0;
                vkCmdBindVertexBuffers(cmd, 0, 1, &buffer_, &offset);
                vkCmdDraw(cmd, static_cast<uint32_t>(vertices_.size()), 1, 0, 0);
            }
        }
        vertices_.clear();
    }
    if (has_instances) {
        draw_instances(cmd);
        for (std::vector<MobInstance>& list : instances_) list.clear();
    }
}

} // namespace vk1
