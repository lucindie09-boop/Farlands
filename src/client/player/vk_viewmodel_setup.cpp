// The first-person hand's GPU setup: its buffer, its two-binding descriptor set and its layout.
// Split out of vk_viewmodel.cpp at the 500-line cap; the draw and the pose stay there.

#include "src/client/player/vk_viewmodel.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/player/vk_viewmodel_internal.hpp"
#include "src/client/player/vk_viewmodel_rig.hpp"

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

// `upload_skin_image` moved to `vk_viewmodel_pipeline.cpp` at the 500-line cap; it is
// declared in `vk_viewmodel_internal.hpp`.

// The set's image bindings are NOT written here: `update` runs before `begin_frame`,
// outside the frame window, while the other slot's submission may still be sampling
// what a set names. `sync_block_array` and `set_skin` only move the latest values;
// `prepare_frame_slot` (`vk_viewmodel_pipeline.cpp`) rewrites each slot's set inside
// `draw`, where `frame_slot()` names the set this frame binds.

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

    // The frame uniforms: the eased cell light and the camera basis, 64 bytes a frame --
    // one buffer a slot, because the slot's previous use is two frames back and its fence
    // was waited in `begin_frame`, which is what makes rewriting it in `draw` safe.
    VkBufferCreateInfo frame_info{};
    frame_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    frame_info.size = 64;
    frame_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    frame_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo frame_alloc{};
    frame_alloc.usage = VMA_MEMORY_USAGE_AUTO;
    frame_alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (vmaCreateBuffer(context.allocator(), &frame_info, &frame_alloc,
                            &frame_buffer_[slot], &frame_allocation_[slot],
                            nullptr) != VK_SUCCESS) {
            std::fprintf(stderr, "viewmodel: vmaCreateBuffer failed for the frame uniforms\n");
            return false;
        }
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
    if (!viewmodel::upload_skin_image(context, 1, 1, white, skin_image_, skin_allocation_,
                                      skin_view_)) {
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

    // One set a frame slot: bindings 0 and 1 are image samplers (the block array and
    // the skin atlas), binding 2 the slot's own frame UBO. A set whose binding 1 had
    // no image would fail validation on the first draw, so every slot's binding 1 is
    // pointed at the 1x1 white stand-in uploaded above until a skin arrives.
    VkDescriptorPoolSize pool_sizes[2]{};
    pool_sizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_sizes[0].descriptorCount = 2 * Context::kFrameSlots;
    pool_sizes[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    pool_sizes[1].descriptorCount = Context::kFrameSlots;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = Context::kFrameSlots;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = pool_sizes;
    if (vkCreateDescriptorPool(context.device(), &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: descriptor pool failed\n");
        vkDestroyDescriptorSetLayout(context.device(), set_layout, nullptr);
        return false;
    }
    VkDescriptorSetLayout slot_layouts[Context::kFrameSlots];
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        slot_layouts[slot] = set_layout;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = Context::kFrameSlots;
    allocate.pSetLayouts = slot_layouts;
    if (vkAllocateDescriptorSets(context.device(), &allocate, set_) != VK_SUCCESS) {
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
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        VkDescriptorBufferInfo frame_write{};
        frame_write.buffer = frame_buffer_[slot];
        frame_write.offset = 0;
        frame_write.range = 64;
        VkWriteDescriptorSet writes[3]{};
        for (int32_t i = 0; i < 3; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = set_[slot];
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
        // What this slot's set was just written with: `prepare_frame_slot` compares
        // the latest values against these and repairs only on a difference.
        bound_block_view_[slot] = block_view_;
        bound_block_sampler_[slot] = block_sampler_;
        bound_skin_view_[slot] = skin_view_;
    }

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
    if (blocks_ == nullptr || context_ == nullptr || set_[0] == VK_NULL_HANDLE) return;
    const VkImageView view = blocks_->view();
    const VkSampler sampler = blocks_->sampler();
    if (view == block_view_ && sampler == block_sampler_) return;
    // Only the latest values move here: `update` runs before `begin_frame`, outside
    // the frame window, while the other slot's submission may still be sampling the
    // old image through its own set. `prepare_frame_slot` rewrites whichever slot's
    // set disagrees inside `draw`, before it is bound.
    block_view_ = view;
    block_sampler_ = sampler;
}

void Viewmodel::set_skin(const farlands::skin::Image& image) {
    if (context_ == nullptr || image.empty() || !farlands::skin::layout_supported(image) ||
        skin_sampler_ == VK_NULL_HANDLE) {
        return;
    }
    // Nothing may still be reading the old image when it is replaced: `wait_frame`
    // now waits BOTH slots' fences, so no submission is in flight on either.
    context_->wait_frame();
    VkImage new_image = VK_NULL_HANDLE;
    VmaAllocation new_allocation = VK_NULL_HANDLE;
    VkImageView new_view = VK_NULL_HANDLE;
    if (!viewmodel::upload_skin_image(*context_, image.width, image.height,
                                      image.pixels.data(), new_image, new_allocation,
                                      new_view)) {
        return;
    }
    if (skin_view_ != VK_NULL_HANDLE || skin_image_ != VK_NULL_HANDLE) {
        // Retire rather than destroy: a slot's set may still name the old image and
        // that slot's frame may still be sampling it. `prepare_frame_slot` frees it
        // at the top of that slot's next `draw`, after `begin_frame` waited its fence.
        RetiredSkin retired{skin_image_, skin_allocation_, skin_view_};
        retired_skins_[context_->frame_slot() % Context::kFrameSlots].push_back(retired);
    }
    skin_image_ = new_image;
    skin_allocation_ = new_allocation;
    skin_view_ = new_view;
    skin_width_ = image.width;
    skin_height_ = image.height;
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
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        for (const RetiredSkin& retired : retired_skins_[slot]) {
            if (retired.view != VK_NULL_HANDLE) {
                vkDestroyImageView(device, retired.view, nullptr);
            }
            if (retired.image != VK_NULL_HANDLE) {
                vmaDestroyImage(context_->allocator(), retired.image, retired.allocation);
            }
        }
        retired_skins_[slot].clear();
        if (frame_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), frame_buffer_[slot],
                             frame_allocation_[slot]);
            frame_buffer_[slot] = VK_NULL_HANDLE;
            frame_allocation_[slot] = VK_NULL_HANDLE;
        }
        if (mesh_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), mesh_buffer_[slot],
                             mesh_allocation_[slot]);
        }
        mesh_buffer_[slot] = VK_NULL_HANDLE;
        mesh_allocation_[slot] = VK_NULL_HANDLE;
        mesh_capacity_[slot] = 0;
        mesh_held_id_[slot] = -2;
        mesh_held_is_item_[slot] = false;
        mesh_draw_count_[slot] = 0;
        set_[slot] = VK_NULL_HANDLE;
        bound_block_view_[slot] = VK_NULL_HANDLE;
        bound_block_sampler_[slot] = VK_NULL_HANDLE;
        bound_skin_view_[slot] = VK_NULL_HANDLE;
    }
    pipeline_ = VK_NULL_HANDLE;
    pipeline_held_ = VK_NULL_HANDLE;
    held_pass_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
    set_layout_ = VK_NULL_HANDLE;
    pool_ = VK_NULL_HANDLE;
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
