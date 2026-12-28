// The UI pass's images and their descriptor set: the gui atlas, the font, the
// inventory panel and the colour wheel, uploaded once and bound for the frame.
// Split from vk_ui_device.cpp when the pair passed the 500-line cap.

#include "src/client/ui/vk_ui.hpp"

#include "src/client/ui/vk_ui_atlas.hpp"
#include "src/client/render/vk_ui_device_internal.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/base/vk_texture_sources.hpp"
#include "src/client/ui/vk_ui_font.hpp"

#include "ui/colour_wheel.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

bool UiRenderer::upload_interface_images(Context& context) {
    const VkDevice device = context.device();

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
    art_campfire_menu_ = atlas.campfire_menu; art_campfire_flame_ = atlas.campfire_flame;
    art_campfire_arrow_ = atlas.campfire_arrow;
    art_campfire_station_hover_ = atlas.campfire_station_hover;
    UiImage panel;
    const bool have_panel = load_ui_image(kPanelPath, panel);
    if (!build_font_atlas(kFontPath, kFontPixelHeight, font_)) {
        std::fprintf(stderr, "ui: no font atlas; text will be missing\n");
    }
    if (!have_gui || !ui_upload_image(context, gui.width, gui.height, VK_FORMAT_R8G8B8A8_UNORM,
                                   gui.pixels, device_->gui_image, device_->gui_allocation, device_->gui_view)) {
        return false;
    }
    if (!have_panel || !ui_upload_image(context, panel.width, panel.height, VK_FORMAT_R8G8B8A8_UNORM,
                                     panel.pixels, device_->panel_image, device_->panel_allocation,
                                     device_->panel_view)) {
        return false;
    }
    if (font_.valid) {
        if (!ui_upload_image(context, font_.width, font_.height, VK_FORMAT_R8_UNORM, font_.pixels,
                          device_->font_image, device_->font_allocation, device_->font_view)) {
            return false;
        }
    }
    // The colour wheel's disc, generated once from the same math the tests pin
    // (`ui/colour_wheel.hpp`): hue on the rim, saturation as radius, at value 1 --
    // the quad's own layer byte carries v, as Godot's circle_shader uniform does.
    constexpr int32_t kWheelSize = 256;
    std::vector<uint8_t> wheel_pixels(static_cast<size_t>(kWheelSize) * kWheelSize * 4);
    farlands::ui::colour_wheel::fill_wheel_rgba(wheel_pixels.data(), kWheelSize);
    if (!ui_upload_image(context, kWheelSize, kWheelSize, VK_FORMAT_R8G8B8A8_UNORM,
                      wheel_pixels, device_->wheel_image, device_->wheel_allocation, device_->wheel_view)) {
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
    if (vkCreateSampler(device, &sampler_info, nullptr, &device_->sampler) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateSampler failed\n");
        return false;
    }
    // The font takes the same NEAREST as everything else: the game's text is pixel art, and a
    // linear tap blends its stems where the engine's own filter keeps them hard.
    VkSamplerCreateInfo font_sampler_info = sampler_info;
    if (vkCreateSampler(device, &font_sampler_info, nullptr, &device_->font_sampler) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateSampler (font) failed\n");
        return false;
    }
    // The wheel is a smooth hue field, not pixel art: LINEAR or the rim bands.
    VkSamplerCreateInfo wheel_sampler_info = sampler_info;
    wheel_sampler_info.magFilter = VK_FILTER_LINEAR;
    wheel_sampler_info.minFilter = VK_FILTER_LINEAR;
    wheel_sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    if (vkCreateSampler(device, &wheel_sampler_info, nullptr, &device_->wheel_sampler) != VK_SUCCESS) {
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
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &device_->set_layout) != VK_SUCCESS) {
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
    if (vkCreateDescriptorPool(device, &descriptor_pool, nullptr, &device_->pool) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateDescriptorPool failed\n");
        return false;
    }
    VkDescriptorSetAllocateInfo set_allocate{};
    set_allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    set_allocate.descriptorPool = device_->pool;
    set_allocate.descriptorSetCount = 1;
    set_allocate.pSetLayouts = &device_->set_layout;
    if (vkAllocateDescriptorSets(device, &set_allocate, &device_->set) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkAllocateDescriptorSets failed\n");
        return false;
    }
    // A font that did not build still needs an image to sample: the GUI atlas is
    // bound in both slots then, and `font_.valid` keeps text out of the batch.
    VkDescriptorImageInfo images[4]{};
    images[0].sampler = device_->sampler;
    images[0].imageView = device_->gui_view;
    images[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[1].sampler = device_->font_sampler;
    images[1].imageView = font_.valid ? device_->font_view : device_->gui_view;
    images[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[2].sampler = device_->sampler;
    images[2].imageView = device_->panel_view;
    images[2].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[3].sampler = device_->wheel_sampler;
    images[3].imageView = device_->wheel_view;
    images[3].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet writes[4]{};
    for (int i = 0; i < 4; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = device_->set;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(device, 4, writes, 0, nullptr);

    std::printf("[v1] ui: %d glyphs at %d px, hotbar atlas %dx%d, inventory atlas %dx%d\n",
                kGlyphCount, kFontPixelHeight, gui.width, gui.height, panel.width, panel.height);
    std::fflush(stdout);
    return true;
}

} // namespace detail
} // namespace vk1
