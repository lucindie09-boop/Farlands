// The first-person hand's GPU setup: its buffer, its one-binding descriptor set and its layout.
// Split out of vk_viewmodel.cpp at the 500-line cap; the draw and the pose stay there.

#include "tools/vk/vk_viewmodel.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_viewmodel_internal.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// The cube's 36 vertices, then the held item's thin extruded sprite in the same buffer.
float g_cube[36 * 9];
float g_sprite[36 * 9];

} // namespace

bool Viewmodel::create(Context& context, VkDescriptorSetLayout block_layout,
                       VkImageView array_view, VkSampler array_sampler, const char* shader_dir) {
    (void)block_layout;  // the hand owns its own one-binding layout: it samples one array
    context_ = &context;
    shader_dir_ = shader_dir;
    viewmodel::build_cube(g_cube);
    viewmodel::build_sprite(g_sprite);
    // The item poses are the game's file, read the way the game reads it: by name, upper-cased.
    std::ifstream items_file("data/items.json", std::ios::binary);
    std::ostringstream items_text;
    items_text << items_file.rdbuf();
    std::string pose_error;
    if (!items_file || !poses_.load_from_json(items_text.str(), &pose_error)) {
        std::fprintf(stderr, "viewmodel: items.json poses not read (%s)\n", pose_error.c_str());
    } else {
        std::printf("[v1] viewmodel: %d item poses from data/items.json\n", poses_.size());
    }

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = 72 * 9 * sizeof(float);
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &allocation_info, &buffer_,
                        &allocation_, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: vmaCreateBuffer failed\n");
        return false;
    }
    void* mapped = nullptr;
    if (vmaMapMemory(context.allocator(), allocation_, &mapped) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: the cube did not map\n");
        return false;
    }
    std::memcpy(mapped, g_cube, sizeof(g_cube));
    std::memcpy(static_cast<char*>(mapped) + sizeof(g_cube), g_sprite, sizeof(g_sprite));
    vmaUnmapMemory(context.allocator(), allocation_);

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &binding;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    if (vkCreateDescriptorSetLayout(context.device(), &layout_info, nullptr, &set_layout)
        != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: descriptor set layout failed\n");
        return false;
    }

    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = 1;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(context.device(), &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: descriptor pool failed\n");
        vkDestroyDescriptorSetLayout(context.device(), set_layout, nullptr);
        return false;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &set_layout;
    if (vkAllocateDescriptorSets(context.device(), &allocate, &set_) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: descriptor set failed\n");
        vkDestroyDescriptorSetLayout(context.device(), set_layout, nullptr);
        return false;
    }
    VkDescriptorImageInfo image{};
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image.imageView = array_view;
    image.sampler = array_sampler;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set_;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(context.device(), 1, &write, 0, nullptr);

    VkPushConstantRange range{};
    range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    range.offset = 0;
    range.size = sizeof(Push);
    VkPipelineLayoutCreateInfo pipeline_layout{};
    pipeline_layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline_layout.setLayoutCount = 1;
    pipeline_layout.pSetLayouts = &set_layout;
    pipeline_layout.pushConstantRangeCount = 1;
    pipeline_layout.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(context.device(), &pipeline_layout, nullptr, &layout_)
        != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: pipeline layout failed\n");
        vkDestroyDescriptorSetLayout(context.device(), set_layout, nullptr);
        return false;
    }
    // The pipeline layout does NOT keep the set layout alive: the spec wants it valid for the
    // layout's whole life, and destroying it here left `layout_` pointing at freed memory, so
    // `vkCreateGraphicsPipelines` faulted inside the driver the first time the hand was drawn.
    set_layout_ = set_layout;
    return true;
}

void Viewmodel::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline_, nullptr);
    if (layout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, layout_, nullptr);
    if (set_layout_ != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
    if (pool_ != VK_NULL_HANDLE) vkDestroyDescriptorPool(device, pool_, nullptr);
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_, allocation_);
    }
    pipeline_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
    set_layout_ = VK_NULL_HANDLE;
    pool_ = VK_NULL_HANDLE;
    set_ = VK_NULL_HANDLE;
    buffer_ = VK_NULL_HANDLE;
    allocation_ = VK_NULL_HANDLE;
    context_ = nullptr;
}

} // namespace detail
} // namespace vk1
