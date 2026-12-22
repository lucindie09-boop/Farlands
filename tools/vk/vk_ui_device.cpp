// The UI pass's device half: the pipeline, the two images and their set. Split
// from vk_ui.cpp, which is the batch builder, when the pair passed 500 lines
// together -- the split the size gate asks for, text moved and not rewritten.

#include "tools/vk/vk_ui.hpp"

#include "tools/vk/vk_ui_atlas.hpp"

#include "tools/vk/vk_context.hpp"

#include "ui/colour_wheel.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The batch builder's own limit (`vk_ui.cpp`): the vertex buffer has to hold every quad it keeps.
constexpr uint32_t kMaxQuads = 8192;
constexpr uint32_t kVerticesPerQuad = 6;
constexpr const char* kFontPath = "assets/fonts/munro.ttf";
// The raster height the font is built at: the game draws its text at the GUI scale's own size, so
// this is a compromise between the small labels (16 px of em at 2x) and the title's wordmark
// (108 px), with linear sampling smoothing the difference.
constexpr int32_t kFontPixelHeight = 36;
// The inventory screen's atlas: the panel, its 36 slots and the crafting boxes.
constexpr const char* kPanelPath = "assets/textures/gui/inventory.png";

VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "ui: cannot open shader %s\n", path.c_str());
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
        std::fprintf(stderr, "ui: shader %s is not SPIR-V\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateShaderModule failed for %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

uint32_t pick_graphics_family(VkPhysicalDevice physical) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
    for (uint32_t i = 0; i < count; ++i) {
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u) {
            return i;
        }
    }
    return UINT32_MAX;
}

// One image, one upload, one waited-on submit: the two UI images are built once.
bool upload_image(Context& context, int32_t width, int32_t height, VkFormat format,
                  const std::vector<uint8_t>& pixels, VkImage& image, VmaAllocation& allocation,
                  VkImageView& view) {
    const VkDevice device = context.device();
    const uint32_t bytes_per_pixel = format == VK_FORMAT_R8_UNORM ? 1u : 4u;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(width) * height * bytes_per_pixel;
    if (pixels.size() != static_cast<std::size_t>(bytes)) {
        std::fprintf(stderr, "ui: %zu bytes for a %dx%d image\n", pixels.size(), width, height);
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
        std::fprintf(stderr, "ui: vmaCreateImage failed\n");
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
            std::memcpy(mapped, pixels.data(), static_cast<std::size_t>(bytes));
            vmaUnmapMemory(context.allocator(), staging_allocation);
            uploaded = true;
        }
    }
    if (uploaded) {
        uploaded = false;
        VkCommandPoolCreateInfo pool_create{};
        pool_create.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_create.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_create.queueFamilyIndex = pick_graphics_family(context.physical_device());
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
                vkCmdCopyBufferToImage(cmd, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       1, &region);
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
                if (context.submit(submit, fence) == VK_SUCCESS) {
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
        std::fprintf(stderr, "ui: the image could not be uploaded\n");
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateImageView failed\n");
        return false;
    }
    return true;
}

} // namespace

bool UiRenderer::create(Context& context, VkDescriptorSetLayout block_layout,
                        const char* shader_dir) {
    context_ = &context;
    const VkDevice device = context.device();
    const std::string dir = shader_dir != nullptr ? shader_dir : "bin/vk";

    // The interface atlas: the hotbar strip, the three heart states and the bubble, laid side by
    // side in one image because this pass samples one gui texture.
    detail::GuiAtlas atlas;
    const bool have_gui = detail::build_gui_atlas(atlas);
    const UiImage& gui = atlas.image;
    hotbar_ = atlas.hotbar;
    heart_ = atlas.heart;
    bubble_ = atlas.bubble;
    art_panel_ = atlas.panel; art_button_ = atlas.button; art_row_button_ = atlas.row_button;
    art_title_button_ = atlas.title_button; art_slider_track_ = atlas.slider_track;
    art_slider_handle_ = atlas.slider_handle; art_undo_ = atlas.undo;
    art_export_ = atlas.export_icon; art_import_ = atlas.import_icon;
    art_settings_ = atlas.settings_icon; art_table_ = atlas.table; art_tooltip_ = atlas.tooltip;
    art_slot_selected_ = atlas.slot_selected; art_slot_hover_ = atlas.slot_hover;
    art_craft_hover_ = atlas.craft_hover; art_out_hover_ = atlas.out_hover;
    art_card_button_ = atlas.card_button; art_close_button_ = atlas.close_button;
    UiImage panel;
    const bool have_panel = load_ui_image(kPanelPath, panel);
    if (!build_font_atlas(kFontPath, kFontPixelHeight, font_)) {
        std::fprintf(stderr, "ui: no font atlas; text will be missing\n");
    }
    if (!have_gui || !upload_image(context, gui.width, gui.height, VK_FORMAT_R8G8B8A8_UNORM,
                                   gui.pixels, gui_image_, gui_allocation_, gui_view_)) {
        return false;
    }
    if (!have_panel || !upload_image(context, panel.width, panel.height, VK_FORMAT_R8G8B8A8_UNORM,
                                     panel.pixels, panel_image_, panel_allocation_,
                                     panel_view_)) {
        return false;
    }
    if (font_.valid) {
        if (!upload_image(context, font_.width, font_.height, VK_FORMAT_R8_UNORM, font_.pixels,
                          font_image_, font_allocation_, font_view_)) {
            return false;
        }
    }
    // The colour wheel's disc, generated once from the same math the tests pin
    // (`ui/colour_wheel.hpp`): hue on the rim, saturation as radius, at value 1 --
    // the quad's own layer byte carries v, as Godot's circle_shader uniform does.
    constexpr int32_t kWheelSize = 256;
    std::vector<uint8_t> wheel_pixels(static_cast<size_t>(kWheelSize) * kWheelSize * 4);
    farlands::ui::colour_wheel::fill_wheel_rgba(wheel_pixels.data(), kWheelSize);
    if (!upload_image(context, kWheelSize, kWheelSize, VK_FORMAT_R8G8B8A8_UNORM,
                      wheel_pixels, wheel_image_, wheel_allocation_, wheel_view_)) {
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
    if (vkCreateSampler(device, &sampler_info, nullptr, &sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateSampler failed\n");
        return false;
    }
    // The font takes the same NEAREST as everything else: the game's text is pixel art, and a
    // linear tap blends its stems where the engine's own filter keeps them hard.
    VkSamplerCreateInfo font_sampler_info = sampler_info;
    if (vkCreateSampler(device, &font_sampler_info, nullptr, &font_sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateSampler (font) failed\n");
        return false;
    }
    // The wheel is a smooth hue field, not pixel art: LINEAR or the rim bands.
    VkSamplerCreateInfo wheel_sampler_info = sampler_info;
    wheel_sampler_info.magFilter = VK_FILTER_LINEAR;
    wheel_sampler_info.minFilter = VK_FILTER_LINEAR;
    wheel_sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    if (vkCreateSampler(device, &wheel_sampler_info, nullptr, &wheel_sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateSampler (wheel) failed\n");
        return false;
    }
    std::printf("[v1] sampler: ui mag=nearest min=nearest, font mag=nearest, wheel linear\n");

    // 0 the hotbar strip, 1 the font, 2 the inventory panel, 3 the colour wheel: the
    // four images the screens are made of.
    VkDescriptorSetLayoutBinding bindings[4]{};
    for (int i = 0; i < 4; ++i) {
        bindings[i].binding = static_cast<uint32_t>(i);
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 4;
    set_info.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &set_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateDescriptorSetLayout failed\n");
        return false;
    }
    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = 4;
    VkDescriptorPoolCreateInfo descriptor_pool{};
    descriptor_pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    descriptor_pool.maxSets = 1;
    descriptor_pool.poolSizeCount = 1;
    descriptor_pool.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(device, &descriptor_pool, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateDescriptorPool failed\n");
        return false;
    }
    VkDescriptorSetAllocateInfo set_allocate{};
    set_allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    set_allocate.descriptorPool = pool_;
    set_allocate.descriptorSetCount = 1;
    set_allocate.pSetLayouts = &set_layout_;
    if (vkAllocateDescriptorSets(device, &set_allocate, &set_) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkAllocateDescriptorSets failed\n");
        return false;
    }
    // A font that did not build still needs an image to sample: the GUI atlas is
    // bound in both slots then, and `font_.valid` keeps text out of the batch.
    VkDescriptorImageInfo images[4]{};
    images[0].sampler = sampler_;
    images[0].imageView = gui_view_;
    images[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[1].sampler = font_sampler_;
    images[1].imageView = font_.valid ? font_view_ : gui_view_;
    images[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[2].sampler = sampler_;
    images[2].imageView = panel_view_;
    images[2].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[3].sampler = wheel_sampler_;
    images[3].imageView = wheel_view_;
    images[3].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet writes[4]{};
    for (int i = 0; i < 4; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(device, 4, writes, 0, nullptr);

    // The batch's buffer: host visible and rewritten every frame, which is what a
    // frame's worth of quads is. `capacity_` quads is well past any screen the game
    // draws: the inventory is 36 slots and the chat a dozen lines. One buffer a frame
    // slot, because the GPU may still be reading the other slot's copy.
    capacity_ = kMaxQuads;
    vertices_.reserve(static_cast<std::size_t>(capacity_) * kVerticesPerQuad);
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = static_cast<VkDeviceSize>(capacity_) * kVerticesPerQuad * sizeof(UiVertex);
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

    const VkShaderModule vert = load_shader(device, dir + "/ui.vert.spv");
    const VkShaderModule frag = load_shader(device, dir + "/ui.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    // The screen size is all the shader needs beyond the vertices: 16 bytes.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = 16;
    const VkDescriptorSetLayout sets[2] = {block_layout, set_layout_};
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = sets;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreatePipelineLayout failed\n");
        vkDestroyShaderModule(device, vert, nullptr);
        vkDestroyShaderModule(device, frag, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(UiVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0].location = 0;
    attributes[0].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[0].offset = offsetof(UiVertex, x);
    attributes[1].location = 1;
    attributes[1].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[1].offset = offsetof(UiVertex, u);
    attributes[2].location = 2;
    attributes[2].format = VK_FORMAT_R8G8B8A8_UNORM;
    attributes[2].offset = offsetof(UiVertex, r);
    attributes[3].location = 3;
    attributes[3].format = VK_FORMAT_R8G8B8A8_UINT;
    attributes[3].offset = offsetof(UiVertex, layer);
    for (auto& attribute : attributes) {
        attribute.binding = 0;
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
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = 4;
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
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    // No depth at all: the UI is over the world and is ordered by the batch.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_FALSE;
    depth.depthWriteEnable = VK_FALSE;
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
    info.renderPass = context.render_pass();
    const VkResult result =
        vkCreateGraphicsPipelines(device, context.pipeline_cache(), 1, &info, nullptr,
                                  &pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    std::printf("[v1] ui: %d glyphs at %d px, hotbar atlas %dx%d, inventory atlas %dx%d\n",
                kGlyphCount, kFontPixelHeight, gui.width, gui.height, panel.width, panel.height);
    std::fflush(stdout);
    return true;
}

} // namespace detail
} // namespace vk1
