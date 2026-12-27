// The UI pass's device half: create() and destroy(), and the draw that records the batch.
// The images and their set are vk_ui_device_images.cpp, the pipeline is
// vk_ui_device_pipeline.cpp, and the helpers they share are vk_ui_device_internal.hpp --
// split when the file passed 500 lines, text moved and not rewritten. `UiRenderer`'s batch
// side stays in ui/vk_ui.cpp; everything here is the render layer's.

#include "src/client/ui/vk_ui.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_ui_device_internal.hpp"

#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {

VkDescriptorSet UiRenderer::descriptor_set() const {
    return device_ != nullptr ? device_->set : VK_NULL_HANDLE;
}

bool UiRenderer::create(Context& context, VkDescriptorSetLayout block_layout,
                        const char* shader_dir) {
    device_ = new UiDevice{};
    device_->context = &context;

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
                            &device_->vertex_buffer[slot], &device_->vertex_allocation[slot],
                            &allocation_info) != VK_SUCCESS) {
            std::fprintf(stderr, "ui: vmaCreateBuffer (batch) failed\n");
            return false;
        }
        device_->mapped[slot] = allocation_info.pMappedData;
        if (device_->mapped[slot] == nullptr) {
            std::fprintf(stderr, "ui: the batch buffer did not map\n");
            return false;
        }
    }


    return create_pipeline(context, block_layout, shader_dir);
}

void UiRenderer::draw(VkCommandBuffer cmd, VkDescriptorSet block_set) {
    if (device_ == nullptr || device_->pipeline == VK_NULL_HANDLE || quad_count_ == 0 ||
        device_->context == nullptr) {
        return;
    }
    // Inside the frame window, so `frame_slot()` names the slot this frame owns.
    const uint32_t slot = device_->context->frame_slot();
    if (device_->mapped[slot] == nullptr) {
        return;
    }
    const std::size_t bytes = vertices_.size() * sizeof(UiVertex);
    std::memcpy(device_->mapped[slot], vertices_.data(), bytes);

    const VkDescriptorSet sets[2] = {block_set, device_->set};
    const VkDeviceSize offset = 0;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, device_->pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, device_->layout, 0, 2, sets,
                            0, nullptr);
    vkCmdBindVertexBuffers(cmd, 0, 1, device_->vertex_buffer + slot, &offset);
    const float screen[4] = {extent_width_, extent_height_, 0.0f, 0.0f};
    vkCmdPushConstants(cmd, device_->layout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                       static_cast<uint32_t>(sizeof(screen)), screen);
    vkCmdDraw(cmd, static_cast<uint32_t>(vertices_.size()), 1, 0, 0);
}

void UiRenderer::destroy() {
    if (device_ == nullptr) {
        return;
    }
    UiDevice* device = device_;
    device_ = nullptr;
    if (device->context == nullptr) {
        delete device;
        return;
    }
    const VkDevice vk_device = device->context->device();
    if (device->pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(vk_device, device->pipeline, nullptr);
        device->pipeline = VK_NULL_HANDLE;
    }
    if (device->layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(vk_device, device->layout, nullptr);
        device->layout = VK_NULL_HANDLE;
    }
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (device->vertex_buffer[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(device->context->allocator(), device->vertex_buffer[slot],
                             device->vertex_allocation[slot]);
            device->vertex_buffer[slot] = VK_NULL_HANDLE;
            device->vertex_allocation[slot] = VK_NULL_HANDLE;
            device->mapped[slot] = nullptr;
        }
    }
    if (device->pool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(vk_device, device->pool, nullptr);
        device->pool = VK_NULL_HANDLE;
        device->set = VK_NULL_HANDLE;
    }
    if (device->set_layout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(vk_device, device->set_layout, nullptr);
        device->set_layout = VK_NULL_HANDLE;
    }
    if (device->sampler != VK_NULL_HANDLE) {
        vkDestroySampler(vk_device, device->sampler, nullptr);
        device->sampler = VK_NULL_HANDLE;
    }
    if (device->font_sampler != VK_NULL_HANDLE) {
        vkDestroySampler(vk_device, device->font_sampler, nullptr);
        device->font_sampler = VK_NULL_HANDLE;
    }
    if (device->wheel_sampler != VK_NULL_HANDLE) {
        vkDestroySampler(vk_device, device->wheel_sampler, nullptr);
        device->wheel_sampler = VK_NULL_HANDLE;
    }
    if (device->wheel_view != VK_NULL_HANDLE) {
        vkDestroyImageView(vk_device, device->wheel_view, nullptr);
        device->wheel_view = VK_NULL_HANDLE;
    }
    if (device->wheel_image != VK_NULL_HANDLE) {
        vmaDestroyImage(device->context->allocator(), device->wheel_image,
                        device->wheel_allocation);
        device->wheel_image = VK_NULL_HANDLE;
        device->wheel_allocation = VK_NULL_HANDLE;
    }
    if (device->panel_view != VK_NULL_HANDLE) {
        vkDestroyImageView(vk_device, device->panel_view, nullptr);
        device->panel_view = VK_NULL_HANDLE;
    }
    if (device->panel_image != VK_NULL_HANDLE) {
        vmaDestroyImage(device->context->allocator(), device->panel_image,
                        device->panel_allocation);
        device->panel_image = VK_NULL_HANDLE;
        device->panel_allocation = VK_NULL_HANDLE;
    }
    if (device->font_view != VK_NULL_HANDLE) {
        vkDestroyImageView(vk_device, device->font_view, nullptr);
        device->font_view = VK_NULL_HANDLE;
    }
    if (device->font_image != VK_NULL_HANDLE) {
        vmaDestroyImage(device->context->allocator(), device->font_image,
                        device->font_allocation);
        device->font_image = VK_NULL_HANDLE;
        device->font_allocation = VK_NULL_HANDLE;
    }
    if (device->gui_view != VK_NULL_HANDLE) {
        vkDestroyImageView(vk_device, device->gui_view, nullptr);
        device->gui_view = VK_NULL_HANDLE;
    }
    if (device->gui_image != VK_NULL_HANDLE) {
        vmaDestroyImage(device->context->allocator(), device->gui_image,
                        device->gui_allocation);
        device->gui_image = VK_NULL_HANDLE;
        device->gui_allocation = VK_NULL_HANDLE;
    }
    device->context = nullptr;
    delete device;
}

} // namespace detail
} // namespace vk1
