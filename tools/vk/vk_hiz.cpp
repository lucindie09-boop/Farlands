// The Hi-Z occlusion pass's GPU objects: four compute pipelines over one
// pipeline layout, the pyramid's image and per-level views, the sampler, the
// descriptor pool and the per-slot draw/verdict buffers. The per-frame half --
// the draw list, the verdict consult and the dispatch recording -- lives in
// vk_hiz_frame.cpp. See vk_hiz.hpp for the contract.

#include "tools/vk/vk_hiz.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_skin_pass_internal.hpp"  // detail::load_shader

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace vk1 {
namespace detail {
namespace {

VkDeviceSize align_up(VkDeviceSize value, VkDeviceSize alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

VkShaderModule hiz_module(VkDevice device, const std::string& path) {
    VkShaderModule module = load_shader(device, path);
    if (module == VK_NULL_HANDLE) {
        std::fprintf(stderr, "hiz: cannot load %s\n", path.c_str());
    }
    return module;
}

VkPipeline hiz_pipeline(VkDevice device, VkPipelineLayout layout, VkShaderModule module) {
    VkComputePipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = module;
    info.stage.pName = "main";
    info.layout = layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline)
        != VK_SUCCESS) {
        std::fprintf(stderr, "hiz: vkCreateComputePipelines failed\n");
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

} // namespace

bool HizOcclusion::create(Context& context, const char* shader_dir) {
    static_assert(kSlots == Context::kFrameSlots,
                  "the verdict ring is indexed by Context::frame_slot()");
    device_ = context.device();
    allocator_ = context.allocator();
    if (device_ == VK_NULL_HANDLE || allocator_ == VK_NULL_HANDLE || shader_dir == nullptr) {
        return false;
    }
    if (!create_pipelines(context, shader_dir) || !create_sets(context)) {
        destroy();
        return false;
    }
    active_ = true;
    return true;
}

bool HizOcclusion::create_pipelines(Context& context, const char* shader_dir) {
    // Set 0 is the pyramid pass's (sampler, per-level storage view, depth);
    // set 1 is the test's (sampler, draw list, verdicts). One pipeline layout
    // carries both plus a 128-byte push range every shader's block fits in.
    VkDescriptorSetLayoutBinding pyramid_bindings[3]{};
    pyramid_bindings[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                           VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    pyramid_bindings[1] = {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1,
                           VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    pyramid_bindings[2] = {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                           VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo pyramid_info{};
    pyramid_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    pyramid_info.bindingCount = 3;
    pyramid_info.pBindings = pyramid_bindings;
    if (vkCreateDescriptorSetLayout(device_, &pyramid_info, nullptr,
                                    &pyramid_set_layout_) != VK_SUCCESS) {
        return false;
    }

    VkDescriptorSetLayoutBinding test_bindings[3]{};
    test_bindings[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                        VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    test_bindings[1] = {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                        VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    test_bindings[2] = {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                        VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo test_info{};
    test_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    test_info.bindingCount = 3;
    test_info.pBindings = test_bindings;
    if (vkCreateDescriptorSetLayout(device_, &test_info, nullptr, &test_set_layout_)
        != VK_SUCCESS) {
        return false;
    }

    const VkDescriptorSetLayout set_layouts[2] = {pyramid_set_layout_, test_set_layout_};
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = set_layouts;
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    push.offset = 0;
    push.size = 128;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device_, &layout_info, nullptr, &pipeline_layout_)
        != VK_SUCCESS) {
        return false;
    }

    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_NEAREST;
    sampler_info.minFilter = VK_FILTER_NEAREST;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(device_, &sampler_info, nullptr, &pyramid_sampler_) != VK_SUCCESS) {
        return false;
    }

    const std::string dir = shader_dir;
    VkShaderModule resolve = hiz_module(device_, dir + "/hiz_depth.comp.spv");
    VkShaderModule resolve_msaa = hiz_module(device_, dir + "/hiz_depth_msaa.spv");
    VkShaderModule mip = hiz_module(device_, dir + "/hiz_mip.comp.spv");
    VkShaderModule test = hiz_module(device_, dir + "/hiz_test.comp.spv");
    if (resolve == VK_NULL_HANDLE || resolve_msaa == VK_NULL_HANDLE
        || mip == VK_NULL_HANDLE || test == VK_NULL_HANDLE) {
        if (resolve != VK_NULL_HANDLE) vkDestroyShaderModule(device_, resolve, nullptr);
        if (resolve_msaa != VK_NULL_HANDLE) vkDestroyShaderModule(device_, resolve_msaa, nullptr);
        if (mip != VK_NULL_HANDLE) vkDestroyShaderModule(device_, mip, nullptr);
        if (test != VK_NULL_HANDLE) vkDestroyShaderModule(device_, test, nullptr);
        return false;
    }
    resolve_pipeline_ = hiz_pipeline(device_, pipeline_layout_, resolve);
    resolve_msaa_pipeline_ = hiz_pipeline(device_, pipeline_layout_, resolve_msaa);
    mip_pipeline_ = hiz_pipeline(device_, pipeline_layout_, mip);
    test_pipeline_ = hiz_pipeline(device_, pipeline_layout_, test);
    vkDestroyShaderModule(device_, resolve, nullptr);
    vkDestroyShaderModule(device_, resolve_msaa, nullptr);
    vkDestroyShaderModule(device_, mip, nullptr);
    vkDestroyShaderModule(device_, test, nullptr);
    return resolve_pipeline_ != VK_NULL_HANDLE && resolve_msaa_pipeline_ != VK_NULL_HANDLE
           && mip_pipeline_ != VK_NULL_HANDLE && test_pipeline_ != VK_NULL_HANDLE;
}

bool HizOcclusion::create_sets(Context& context) {
    // The test sets: one per slot, bindings 1 and 2 following that slot's
    // draw/verdict buffers (write_slot_descriptors runs again whenever
    // ensure_capacity rebuilds them). The pyramid sets are per mip LEVEL, not
    // per slot -- a command buffer cannot retarget a bound set between
    // dispatches, so each level gets its own set with its storage view baked
    // in; sync_pyramid allocates them once the mip count is known. The pool is
    // sized for the largest pyramid a window can ask for.
    VkDescriptorPoolSize sizes[3]{};
    sizes[0] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 96};
    sizes[1] = {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 40};
    sizes[2] = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 8};
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 64;
    pool_info.poolSizeCount = 3;
    pool_info.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device_, &pool_info, nullptr, &descriptor_pool_)
        != VK_SUCCESS) {
        return false;
    }

    VkDescriptorSetLayout test_layouts[kSlots];
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        test_layouts[slot] = test_set_layout_;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = descriptor_pool_;
    allocate.descriptorSetCount = kSlots;
    allocate.pSetLayouts = test_layouts;
    if (vkAllocateDescriptorSets(device_, &allocate, test_sets_) != VK_SUCCESS) {
        return false;
    }
    // The pyramid sampler binding is written by write_pyramid_sets once the
    // image exists; the buffer bindings by write_slot_descriptors once the
    // buffers do. Nothing binds a set before both have run.
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        write_slot_descriptors(slot);
    }
    return true;
}

void HizOcclusion::write_slot_descriptors(uint32_t slot) {
    // Test set bindings 1 and 2: the slot buffer's draw and verdict regions.
    // Called after every buffer (re)build; the ranges move with the capacity.
    const SlotBuffers& buffers = slots_[slot];
    if (buffers.buffer == VK_NULL_HANDLE || buffers.mapped == nullptr) {
        return;
    }
    VkDescriptorBufferInfo draw_info{};
    draw_info.buffer = buffers.buffer;
    draw_info.offset = 0;
    draw_info.range = static_cast<VkDeviceSize>(buffers.capacity) * 32u;
    VkDescriptorBufferInfo verdict_info{};
    verdict_info.buffer = buffers.buffer;
    verdict_info.offset = static_cast<VkDeviceSize>(buffers.verdicts_offset);
    verdict_info.range = static_cast<VkDeviceSize>(buffers.capacity) * 4u;
    VkWriteDescriptorSet writes[2]{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = test_sets_[slot];
    writes[0].dstBinding = 1;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[0].pBufferInfo = &draw_info;
    writes[1] = writes[0];
    writes[1].dstBinding = 2;
    writes[1].pBufferInfo = &verdict_info;
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
}

void HizOcclusion::write_pyramid_sets(VkImageView depth_view) {
    // One set per mip level, all three bindings at once: 0 samples the whole
    // chain, 1 stores THIS level (the mip loop binds level L's set for level
    // L), 2 reads the scene depth. Called when the pyramid is built and when
    // the depth view changes; the values are otherwise identical, and a set a
    // pending command buffer still references must not be rewritten.
    if (pyramid_sets_.empty() || pyramid_view_ == VK_NULL_HANDLE
        || depth_view == VK_NULL_HANDLE) {
        return;
    }
    written_depth_view_ = depth_view;
    const size_t levels = pyramid_sets_.size();
    std::vector<VkWriteDescriptorSet> writes(levels * 3 + kSlots);
    std::vector<VkDescriptorImageInfo> sampler_infos(levels + kSlots);
    std::vector<VkDescriptorImageInfo> storage_infos(levels);
    std::vector<VkDescriptorImageInfo> depth_infos(levels);
    VkWriteDescriptorSet* out = writes.data();
    for (uint32_t level = 0; level < levels; ++level) {
        sampler_infos[level] = {pyramid_sampler_, pyramid_view_,
                                VK_IMAGE_LAYOUT_GENERAL};
        storage_infos[level] = {VK_NULL_HANDLE, mip_views_[level],
                                VK_IMAGE_LAYOUT_GENERAL};
        depth_infos[level] = {pyramid_sampler_, depth_view,
                              VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        out[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        out[0].dstSet = pyramid_sets_[level];
        out[0].dstBinding = 0;
        out[0].descriptorCount = 1;
        out[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        out[0].pImageInfo = &sampler_infos[level];
        out[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        out[1].dstSet = pyramid_sets_[level];
        out[1].dstBinding = 1;
        out[1].descriptorCount = 1;
        out[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        out[1].pImageInfo = &storage_infos[level];
        out[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        out[2].dstSet = pyramid_sets_[level];
        out[2].dstBinding = 2;
        out[2].descriptorCount = 1;
        out[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        out[2].pImageInfo = &depth_infos[level];
        out += 3;
    }
    // The test sets sample the same chain: binding 0 on each slot's set.
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        sampler_infos[levels + slot] = {pyramid_sampler_, pyramid_view_,
                                        VK_IMAGE_LAYOUT_GENERAL};
        out->sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        out->dstSet = test_sets_[slot];
        out->dstBinding = 0;
        out->descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        out->descriptorCount = 1;
        out->pImageInfo = &sampler_infos[levels + slot];
        ++out;
    }
    vkUpdateDescriptorSets(device_, static_cast<uint32_t>(writes.size()), writes.data(), 0,
                           nullptr);
}

bool HizOcclusion::sync_pyramid(Context& context, uint32_t width, uint32_t height) {
    // The pyramid follows the scene extent: a resize rebuilds it, and the
    // first build defers the UNDEFINED->GENERAL transition to record()'s
    // barrier. Mip count covers the larger side so the chain always bottoms
    // out at 1x1.
    if (width == pyramid_w_ && height == pyramid_h_ && pyramid_image_ != VK_NULL_HANDLE) {
        return true;
    }
    destroy_pyramid();
    pyramid_w_ = width;
    pyramid_h_ = height;
    pyramid_mips_ = 0;
    for (uint32_t m = 0; m < 32; ++m) {
        const uint32_t mw = width >> m;
        const uint32_t mh = height >> m;
        if ((mw <= 1 && mh <= 1) || m == 31) {
            pyramid_mips_ = m + 1;
            break;
        }
    }
    if (pyramid_mips_ == 0 || pyramid_w_ == 0 || pyramid_h_ == 0) {
        return false;
    }

    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_R32_SFLOAT;
    image.extent = {pyramid_w_, pyramid_h_, 1};
    image.mipLevels = pyramid_mips_;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    allocation.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    if (vmaCreateImage(context.allocator(), &image, &allocation, &pyramid_image_,
                       &pyramid_allocation_, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "hiz: the depth pyramid image failed\n");
        pyramid_image_ = VK_NULL_HANDLE;
        return false;
    }

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = pyramid_image_;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = VK_FORMAT_R32_SFLOAT;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, pyramid_mips_, 0, 1};
    if (vkCreateImageView(device_, &view, nullptr, &pyramid_view_) != VK_SUCCESS) {
        return false;
    }
    mip_views_.resize(pyramid_mips_);
    for (uint32_t level = 0; level < pyramid_mips_; ++level) {
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
        if (vkCreateImageView(device_, &view, nullptr, &mip_views_[level]) != VK_SUCCESS) {
            return false;
        }
    }
    pyramid_general_ = false;

    // One set per mip level, all sharing the pyramid layout: level L's set
    // stores into mip L. The mip count is only known now, so allocation
    // lives here; write_pyramid_sets fills the bindings on every record.
    if (!pyramid_sets_.empty()) {
        vkFreeDescriptorSets(device_, descriptor_pool_,
                             static_cast<uint32_t>(pyramid_sets_.size()),
                             pyramid_sets_.data());
        pyramid_sets_.clear();
    }
    pyramid_sets_.resize(pyramid_mips_);
    std::vector<VkDescriptorSetLayout> layouts(pyramid_mips_, pyramid_set_layout_);
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = descriptor_pool_;
    allocate.descriptorSetCount = pyramid_mips_;
    allocate.pSetLayouts = layouts.data();
    if (vkAllocateDescriptorSets(device_, &allocate, pyramid_sets_.data()) != VK_SUCCESS) {
        pyramid_sets_.clear();
        return false;
    }
    written_depth_view_ = VK_NULL_HANDLE;  // record() writes the bindings now
    return true;
}

void HizOcclusion::destroy_pyramid() {
    for (VkImageView view : mip_views_) {
        if (view != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, view, nullptr);
        }
    }
    mip_views_.clear();
    if (pyramid_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, pyramid_view_, nullptr);
        pyramid_view_ = VK_NULL_HANDLE;
    }
    if (pyramid_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, pyramid_image_, pyramid_allocation_);
        pyramid_image_ = VK_NULL_HANDLE;
        pyramid_allocation_ = VK_NULL_HANDLE;
    }
    pyramid_w_ = pyramid_h_ = pyramid_mips_ = 0;
    pyramid_general_ = false;
}

bool HizOcclusion::rebuild_slot_buffers(Context& context, uint32_t slot,
                                        uint32_t capacity) {
    SlotBuffers& buffers = slots_[slot];
    if (buffers.buffer != VK_NULL_HANDLE) {
        vmaUnmapMemory(context.allocator(), buffers.allocation);
        vmaDestroyBuffer(context.allocator(), buffers.buffer, buffers.allocation);
        buffers = SlotBuffers{};
    }
    // Draws: two vec4 (32 B) per drawable. Verdicts: one u32 per drawable,
    // offset-aligned for the descriptor's storage offset rules.
    const VkDeviceSize draws_bytes = static_cast<VkDeviceSize>(capacity) * 32u;
    const VkDeviceSize verdicts_offset = align_up(draws_bytes, 256);
    const VkDeviceSize total = verdicts_offset + static_cast<VkDeviceSize>(capacity) * 4u;
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = total;
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT
                            | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &allocation_info,
                        &buffers.buffer, &buffers.allocation, &info) != VK_SUCCESS
        || info.pMappedData == nullptr) {
        std::fprintf(stderr, "hiz: the draw/verdict buffer failed\n");
        buffers.buffer = VK_NULL_HANDLE;
        return false;
    }
    buffers.mapped = info.pMappedData;
    buffers.capacity = capacity;
    buffers.verdicts_offset = static_cast<size_t>(verdicts_offset);
    // Fresh verdicts read "visible": a slot the GPU has never answered for
    // must draw, not disappear. The draw region needs no init -- the shader
    // guards on the pushed count.
    uint32_t* verdicts = reinterpret_cast<uint32_t*>(
        static_cast<uint8_t*>(buffers.mapped) + buffers.verdicts_offset);
    for (uint32_t i = 0; i < capacity; ++i) {
        verdicts[i] = 1u;
    }
    write_slot_descriptors(slot);
    return true;
}

void HizOcclusion::destroy() {
    if (device_ == VK_NULL_HANDLE) {
        return;
    }
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        SlotBuffers& buffers = slots_[slot];
        if (buffers.buffer != VK_NULL_HANDLE && allocator_ != VK_NULL_HANDLE) {
            vmaUnmapMemory(allocator_, buffers.allocation);
            vmaDestroyBuffer(allocator_, buffers.buffer, buffers.allocation);
        }
        buffers = SlotBuffers{};
    }
    destroy_pyramid();
    if (descriptor_pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
        descriptor_pool_ = VK_NULL_HANDLE;
    }
    if (pyramid_sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device_, pyramid_sampler_, nullptr);
        pyramid_sampler_ = VK_NULL_HANDLE;
    }
    for (VkPipeline* pipeline : {&resolve_pipeline_, &resolve_msaa_pipeline_, &mip_pipeline_,
                                 &test_pipeline_}) {
        if (*pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(device_, *pipeline, nullptr);
            *pipeline = VK_NULL_HANDLE;
        }
    }
    if (pipeline_layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
        pipeline_layout_ = VK_NULL_HANDLE;
    }
    if (pyramid_set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device_, pyramid_set_layout_, nullptr);
        pyramid_set_layout_ = VK_NULL_HANDLE;
    }
    if (test_set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device_, test_set_layout_, nullptr);
        test_set_layout_ = VK_NULL_HANDLE;
    }
    // The pyramid needs the allocator, which only Context still holds at
    // teardown: callers destroy() before context.destroy(), and the pyramid's
    // last destroy_pyramid ran with a live allocator_. SceneResources::destroy
    // orders it that way.
    active_ = false;
    enabled_ = true;
}

} // namespace detail
} // namespace vk1
