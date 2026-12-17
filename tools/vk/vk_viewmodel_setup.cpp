// The first-person hand's GPU setup: its buffer, its two-binding descriptor set and its layout.
// Split out of vk_viewmodel.cpp at the 500-line cap; the draw and the pose stay there.

#include "tools/vk/vk_viewmodel.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_viewmodel_internal.hpp"
#include "tools/vk/vk_viewmodel_rig.hpp"

#include "core/skin_pixels.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// The cube's 36 vertices, then the arm's own mesh -- the glb's 36 triangles' worth of
// vertices (`vk_viewmodel_glb.cpp`), or the sleeve cube when the model cannot be read.
// The held item's sprite and the shaped blocks live in `mesh_buffer_`, uploaded per id.
float g_cube[36 * 9];
float g_arm[64 * 9];
// Where the arm's vertices start, in floats: after the cube.
constexpr int32_t kArmOffsetFloats = 36 * 9;

// One image, one upload, one waited-on submit: the skin atlas is built once (white at
// create, the player's skin when the run hands it over). The shape is `vk_ui_device.cpp`'s
// own, which is where the HUD's two images come from.
bool upload_skin_image(Context& context, int32_t width, int32_t height, const uint8_t* pixels,
                       VkImage& image, VmaAllocation& allocation, VkImageView& view) {
    const VkDevice device = context.device();
    const VkFormat format = VK_FORMAT_R8G8B8A8_SRGB;
    const VkDeviceSize bytes =
        static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * 4u;
    if (width <= 0 || height <= 0 || pixels == nullptr) {
        return false;
    }

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = format;
    image_info.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo image_allocation{};
    image_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &image_info, &image_allocation, &image, &allocation,
                       nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: vmaCreateImage failed for the skin\n");
        return false;
    }

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = bytes;
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    VmaAllocationCreateInfo staging_info{};
    staging_info.usage = VMA_MEMORY_USAGE_AUTO;
    staging_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    bool uploaded = false;
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &staging_info, &staging,
                        &staging_allocation, nullptr) == VK_SUCCESS) {
        void* mapped = nullptr;
        if (vmaMapMemory(context.allocator(), staging_allocation, &mapped) == VK_SUCCESS) {
            std::memcpy(mapped, pixels, static_cast<std::size_t>(bytes));
            vmaUnmapMemory(context.allocator(), staging_allocation);
            uploaded = true;
        }
    }
    if (uploaded) {
        uploaded = false;
        VkCommandPoolCreateInfo pool_create{};
        pool_create.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_create.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_create.queueFamilyIndex = context.graphics_queue_family();
        VkCommandPool pool = VK_NULL_HANDLE;
        if (vkCreateCommandPool(device, &pool_create, nullptr, &pool) == VK_SUCCESS) {
            VkCommandBufferAllocateInfo allocate{};
            allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            allocate.commandPool = pool;
            allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            allocate.commandBufferCount = 1;
            VkCommandBuffer cmd = VK_NULL_HANDLE;
            if (vkAllocateCommandBuffers(device, &allocate, &cmd) == VK_SUCCESS) {
                VkCommandBufferBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                vkBeginCommandBuffer(cmd, &begin);
                VkImageMemoryBarrier to_transfer{};
                to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                to_transfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.image = image;
                to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                     &to_transfer);
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {static_cast<uint32_t>(width),
                                      static_cast<uint32_t>(height), 1};
                vkCmdCopyBufferToImage(cmd, staging, image,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                VkImageMemoryBarrier to_shader = to_transfer;
                to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                                     nullptr, 1, &to_shader);
                vkEndCommandBuffer(cmd);
                VkSubmitInfo submit{};
                submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                submit.commandBufferCount = 1;
                submit.pCommandBuffers = &cmd;
                VkFenceCreateInfo fence_info{};
                fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
                VkFence fence = VK_NULL_HANDLE;
                vkCreateFence(device, &fence_info, nullptr, &fence);
                if (vkQueueSubmit(context.queue(), 1, &submit, fence) == VK_SUCCESS) {
                    vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
                    uploaded = true;
                }
                vkDestroyFence(device, fence, nullptr);
            }
            vkDestroyCommandPool(device, pool, nullptr);
        }
    }
    vmaDestroyBuffer(context.allocator(), staging, staging_allocation);
    if (!uploaded) {
        std::fprintf(stderr, "viewmodel: the skin image could not be uploaded\n");
        vmaDestroyImage(context.allocator(), image, allocation);
        image = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: vkCreateImageView failed for the skin\n");
        vmaDestroyImage(context.allocator(), image, allocation);
        image = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

// The set's second binding, rewritten whenever the skin image is replaced. A set whose
// binding 1 had no image would fail validation on the first draw, so the layout's second
// binding is pointed at the 1x1 white image at create and at the skin once a run hands one.
void write_skin_binding(VkDevice device, VkDescriptorSet set, VkImageView view, VkSampler sampler) {
    VkDescriptorImageInfo info{};
    info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    info.imageView = view;
    info.sampler = sampler;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 1;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
}

} // namespace

bool Viewmodel::create(Context& context, VkDescriptorSetLayout block_layout,
                       const TextureArray& array, const char* shader_dir,
                       VkDescriptorSetLayout environment_layout) {
    (void)block_layout;  // the hand owns its own layout: the block array, the skin atlas,
                         // the frame uniforms and the environment set
    context_ = &context;
    shader_dir_ = shader_dir;
    env_layout_ = environment_layout;
    blocks_ = &array;
    block_view_ = array.view();
    block_sampler_ = array.sampler();
    viewmodel::build_cube(g_cube);
    // The arm is the game's own mesh -- player.glb node 3 with the game's UV fix --
    // when the file reads; the sleeve-textured cube stays as the fallback.
    arm_vertex_count_ = 36;
    {
        std::vector<float> arm;
        if (viewmodel_rig::arm_vertices(arm) && !arm.empty()) {
            const std::size_t floats = arm.size();
            if (floats <= sizeof(g_arm) / sizeof(float)) {
                std::memcpy(g_arm, arm.data(), floats * sizeof(float));
                arm_vertex_count_ = static_cast<int32_t>(floats / 9);
            }
            std::printf("[v1] viewmodel: arm mesh from player.glb, %d vertices\n",
                        arm_vertex_count_);
        } else {
            viewmodel::build_arm(g_arm, farlands::skin::kLayoutSize);
            std::printf("[v1] viewmodel: arm mesh fallback (player.glb unread)\n");
        }
    }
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
    buffer_info.size = (kArmOffsetFloats + arm_vertex_count_ * 9) * sizeof(float);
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
    std::memcpy(static_cast<char*>(mapped) + sizeof(g_cube), g_arm,
                static_cast<std::size_t>(arm_vertex_count_) * 9 * sizeof(float));
    vmaUnmapMemory(context.allocator(), allocation_);

    // The frame uniforms: the eased cell light and the camera basis, 64 bytes a frame.
    VkBufferCreateInfo frame_info{};
    frame_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    frame_info.size = 64;
    frame_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    frame_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo frame_alloc{};
    frame_alloc.usage = VMA_MEMORY_USAGE_AUTO;
    frame_alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context.allocator(), &frame_info, &frame_alloc, &frame_buffer_,
                        &frame_allocation_, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: vmaCreateBuffer failed for the frame uniforms\n");
        return false;
    }

    // The skin's sampler: nearest, clamped, the same hint the textured body pass gives the
    // same atlas (`vk_skin_pass.cpp`), so the arm's sleeve matches the body's arm.
    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_NEAREST;
    sampler_info.minFilter = VK_FILTER_NEAREST;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(context.device(), &sampler_info, nullptr, &skin_sampler_)
        != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: skin sampler failed\n");
        return false;
    }
    // The stand-in skin: one texel with alpha 0, so binding 1 is a valid image from the first
    // frame and a sample of it before a skin arrives is the arm's flat tone, not a colour.
    const uint8_t white[4] = {255, 255, 255, 0};
    if (!upload_skin_image(context, 1, 1, white, skin_image_, skin_allocation_, skin_view_)) {
        return false;
    }

    VkDescriptorSetLayoutBinding bindings[3]{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[2].descriptorCount = 1;
    bindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 3;
    layout_info.pBindings = bindings;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    if (vkCreateDescriptorSetLayout(context.device(), &layout_info, nullptr, &set_layout)
        != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: descriptor set layout failed\n");
        return false;
    }

    VkDescriptorPoolSize pool_sizes[2]{};
    pool_sizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_sizes[0].descriptorCount = 2;
    pool_sizes[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    pool_sizes[1].descriptorCount = 1;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = pool_sizes;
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
    VkDescriptorImageInfo block_image{};
    block_image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    block_image.imageView = block_view_;
    block_image.sampler = block_sampler_;
    VkDescriptorImageInfo skin_info{};
    skin_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    skin_info.imageView = skin_view_;
    skin_info.sampler = skin_sampler_;
    VkDescriptorBufferInfo frame_write{};
    frame_write.buffer = frame_buffer_;
    frame_write.offset = 0;
    frame_write.range = 64;
    VkWriteDescriptorSet writes[3]{};
    for (int32_t i = 0; i < 3; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        if (i < 2) {
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[i].pImageInfo = i == 0 ? &block_image : &skin_info;
        } else {
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            writes[i].pBufferInfo = &frame_write;
        }
    }
    vkUpdateDescriptorSets(context.device(), 3, writes, 0, nullptr);

    VkPushConstantRange range{};
    range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    range.offset = 0;
    range.size = sizeof(Push);
    const VkDescriptorSetLayout set_layouts[2] = {set_layout, env_layout_};
    VkPipelineLayoutCreateInfo pipeline_layout{};
    pipeline_layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline_layout.setLayoutCount = 2;
    pipeline_layout.pSetLayouts = set_layouts;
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

void Viewmodel::sync_block_array() {
    if (blocks_ == nullptr || context_ == nullptr || set_ == VK_NULL_HANDLE) return;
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
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(context_->device(), 1, &write, 0, nullptr);
}

void Viewmodel::set_skin(const farlands::skin::Image& image) {
    if (context_ == nullptr || image.empty() || !farlands::skin::layout_supported(image) ||
        skin_sampler_ == VK_NULL_HANDLE) {
        return;
    }
    const VkDevice device = context_->device();
    // Nothing may still be reading the old image or its descriptor when they are replaced.
    context_->wait_frame();
    VkImage new_image = VK_NULL_HANDLE;
    VmaAllocation new_allocation = VK_NULL_HANDLE;
    VkImageView new_view = VK_NULL_HANDLE;
    if (!upload_skin_image(*context_, image.width, image.height, image.pixels.data(), new_image,
                           new_allocation, new_view)) {
        return;
    }
    if (skin_view_ != VK_NULL_HANDLE) vkDestroyImageView(device, skin_view_, nullptr);
    if (skin_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), skin_image_, skin_allocation_);
    }
    skin_image_ = new_image;
    skin_allocation_ = new_allocation;
    skin_view_ = new_view;
    skin_width_ = image.width;
    skin_height_ = image.height;
    write_skin_binding(device, set_, skin_view_, skin_sampler_);
    skin_ready_ = true;
}

void Viewmodel::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline_, nullptr);
    if (pipeline_held_ != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline_held_, nullptr);
    if (layout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, layout_, nullptr);
    if (set_layout_ != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
    if (pool_ != VK_NULL_HANDLE) vkDestroyDescriptorPool(device, pool_, nullptr);
    if (skin_sampler_ != VK_NULL_HANDLE) vkDestroySampler(device, skin_sampler_, nullptr);
    if (skin_view_ != VK_NULL_HANDLE) vkDestroyImageView(device, skin_view_, nullptr);
    if (skin_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), skin_image_, skin_allocation_);
    }
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_, allocation_);
    }
    if (frame_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), frame_buffer_, frame_allocation_);
        frame_buffer_ = VK_NULL_HANDLE;
        frame_allocation_ = VK_NULL_HANDLE;
    }
    if (mesh_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), mesh_buffer_, mesh_allocation_);
    }
    pipeline_ = VK_NULL_HANDLE;
    pipeline_held_ = VK_NULL_HANDLE;
    held_pass_ = VK_NULL_HANDLE;
    mesh_buffer_ = VK_NULL_HANDLE;
    mesh_allocation_ = VK_NULL_HANDLE;
    mesh_capacity_ = 0;
    mesh_held_id_ = -2;
    mesh_draw_count_ = 0;
    layout_ = VK_NULL_HANDLE;
    set_layout_ = VK_NULL_HANDLE;
    pool_ = VK_NULL_HANDLE;
    set_ = VK_NULL_HANDLE;
    skin_sampler_ = VK_NULL_HANDLE;
    skin_view_ = VK_NULL_HANDLE;
    skin_image_ = VK_NULL_HANDLE;
    skin_allocation_ = VK_NULL_HANDLE;
    skin_ready_ = false;
    buffer_ = VK_NULL_HANDLE;
    allocation_ = VK_NULL_HANDLE;
    context_ = nullptr;
}

} // namespace detail
} // namespace vk1
