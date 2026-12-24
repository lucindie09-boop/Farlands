// The UI pass's device half: create() and destroy(). The images and their set are
// vk_ui_device_images.cpp, the pipeline is vk_ui_device_pipeline.cpp, and the helpers
// they share are vk_ui_device_internal.hpp -- split when the file passed 500 lines,
// text moved and not rewritten.

#include "src/client/ui/vk_ui.hpp"

#include "src/client/render/vk_context.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The batch builder's own limit (`vk_ui.cpp`): the vertex buffer has to hold every quad it keeps.
constexpr uint32_t kMaxQuads = 8192;
constexpr uint32_t kVerticesPerQuad = 6;

} // namespace

bool UiRenderer::create(Context& context, VkDescriptorSetLayout block_layout,
                        const char* shader_dir) {
    context_ = &context;

    if (!upload_interface_images(context)) {
        return false;
    }


    // The batch's buffer: host visible and rewritten every frame, which is what a
    // frame's worth of quads is. `capacity_` quads is well past any screen the game
    // draws: the inventory is 36 slots and the chat a dozen lines. One buffer a frame
    // slot, because the GPU may still be reading the other slot's copy.
    capacity_ = kMaxQuads;
    vertices_.reserve(static_cast<std::size_t>(capacity_) * kVerticesPerQuad);
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = static_cast<VkDeviceSize>(capacity_) *
                       static_cast<VkDeviceSize>(kVerticesPerQuad) *
                       static_cast<VkDeviceSize>(sizeof(UiVertex));
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo buffer_allocation{};
    buffer_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    buffer_allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                            | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        VmaAllocationInfo allocation_info{};
        if (vmaCreateBuffer(context.allocator(), &buffer_info, &buffer_allocation,
                            &vertex_buffer_[slot], &vertex_allocation_[slot],
                            &allocation_info) != VK_SUCCESS) {
            std::fprintf(stderr, "ui: vmaCreateBuffer (batch) failed\n");
            return false;
        }
        mapped_[slot] = allocation_info.pMappedData;
        if (mapped_[slot] == nullptr) {
            std::fprintf(stderr, "ui: the batch buffer did not map\n");
            return false;
        }
    }


    return create_pipeline(context, block_layout, shader_dir);
}

void UiRenderer::destroy() {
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
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (vertex_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), vertex_buffer_[slot],
                             vertex_allocation_[slot]);
            vertex_buffer_[slot] = VK_NULL_HANDLE;
            vertex_allocation_[slot] = VK_NULL_HANDLE;
            mapped_[slot] = nullptr;
        }
    }
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
        set_ = VK_NULL_HANDLE;
    }
    if (set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
        set_layout_ = VK_NULL_HANDLE;
    }
    if (sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }
    if (font_sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, font_sampler_, nullptr);
        font_sampler_ = VK_NULL_HANDLE;
    }
    if (wheel_sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, wheel_sampler_, nullptr);
        wheel_sampler_ = VK_NULL_HANDLE;
    }
    if (wheel_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, wheel_view_, nullptr);
        wheel_view_ = VK_NULL_HANDLE;
    }
    if (wheel_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), wheel_image_, wheel_allocation_);
        wheel_image_ = VK_NULL_HANDLE;
        wheel_allocation_ = VK_NULL_HANDLE;
    }
    if (panel_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, panel_view_, nullptr);
        panel_view_ = VK_NULL_HANDLE;
    }
    if (panel_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), panel_image_, panel_allocation_);
        panel_image_ = VK_NULL_HANDLE;
        panel_allocation_ = VK_NULL_HANDLE;
    }
    if (font_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, font_view_, nullptr);
        font_view_ = VK_NULL_HANDLE;
    }
    if (font_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), font_image_, font_allocation_);
        font_image_ = VK_NULL_HANDLE;
        font_allocation_ = VK_NULL_HANDLE;
    }
    if (gui_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, gui_view_, nullptr);
        gui_view_ = VK_NULL_HANDLE;
    }
    if (gui_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), gui_image_, gui_allocation_);
        gui_image_ = VK_NULL_HANDLE;
        gui_allocation_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

} // namespace detail
} // namespace vk1
