#include "src/client/render/vk_sun_shadow.hpp"

#include "src/client/render/vk_render_device.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace vk1 {
namespace {

VkShaderModule load_module(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return VK_NULL_HANDLE;
    }
    std::vector<uint32_t> words;
    uint32_t word = 0;
    while (std::fread(&word, sizeof(word), 1, file) == 1) {
        words.push_back(word);
    }
    std::fclose(file);
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = words.size() * sizeof(uint32_t);
    info.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (words.empty() || vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return module;
}

} // namespace

bool SunShadow::create(Context& context, VkDescriptorSetLayout textures,
                       VkDescriptorSetLayout environment, const char* shader_dir,
                       std::string& why) {
    context_ = &context;
    const VkDevice device = context.device();
    const auto fail = [&why](const char* what) {
        why = what;
        return false;
    };
    if (!params_.create(context)) {
        return fail("sun shadow draw parameters");
    }

    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_D32_SFLOAT;
    image.extent = {kSize, kSize, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &image, &memory, &image_, &allocation_, nullptr)
        != VK_SUCCESS) {
        return fail("sun shadow image");
    }
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = image_;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = image.format;
    view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &view, nullptr, &view_) != VK_SUCCESS) {
        return fail("sun shadow view");
    }

    VkAttachmentDescription attachment{};
    attachment.format = image.format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    const VkAttachmentReference depth_ref{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.pDepthStencilAttachment = &depth_ref;
    const VkPipelineStageFlags tests = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
                                       | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    VkSubpassDependency dependencies[2]{};
    dependencies[0] = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, tests,
                       VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, 0};
    dependencies[1] = {0, VK_SUBPASS_EXTERNAL, tests, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                       VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, 0};
    VkRenderPassCreateInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    pass.attachmentCount = 1;
    pass.pAttachments = &attachment;
    pass.subpassCount = 1;
    pass.pSubpasses = &subpass;
    pass.dependencyCount = 2;
    pass.pDependencies = dependencies;
    if (vkCreateRenderPass(device, &pass, nullptr, &pass_) != VK_SUCCESS) {
        return fail("sun shadow render pass");
    }
    VkFramebufferCreateInfo framebuffer{};
    framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebuffer.renderPass = pass_;
    framebuffer.attachmentCount = 1;
    framebuffer.pAttachments = &view_;
    framebuffer.width = kSize;
    framebuffer.height = kSize;
    framebuffer.layers = 1;
    if (vkCreateFramebuffer(device, &framebuffer, nullptr, &framebuffer_) != VK_SUCCESS) {
        return fail("sun shadow framebuffer");
    }

    // Sets 0 and 2 are the ones the shaders read; 1 only holds its place.
    const VkDescriptorSetLayout sets[3] = {textures, environment, params_.set_layout()};
    const VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 16};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 3;
    layout.pSetLayouts = sets;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout, nullptr, &layout_) != VK_SUCCESS) {
        return fail("sun shadow pipeline layout");
    }

    const std::string dir = shader_dir;
    const VkShaderModule vert = load_module(device, dir + "/sun_shadow.vert.spv");
    const VkShaderModule frag = load_module(device, dir + "/sun_shadow.frag.spv");
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (int i = 0; i < 2; ++i) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[i].module = i == 0 ? vert : frag;
        stages[i].pName = "main";
    }
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    const VkViewport viewport{0.0f, 0.0f, float(kSize), float(kSize), 0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, {kSize, kSize}};
    VkPipelineViewportStateCreateInfo viewports{};
    viewports.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewports.viewportCount = 1;
    viewports.pViewports = &viewport;
    viewports.scissorCount = 1;
    viewports.pScissors = &scissor;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.stageCount = 2;
    pipeline.pStages = stages;
    pipeline.pVertexInputState = &input;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState = &viewports;
    pipeline.pRasterizationState = &raster;
    pipeline.pMultisampleState = &multisample;
    pipeline.pDepthStencilState = &depth;
    pipeline.layout = layout_;
    pipeline.renderPass = pass_;
    const bool built =
        vert != VK_NULL_HANDLE && frag != VK_NULL_HANDLE
        && vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline, nullptr, &pipeline_)
               == VK_SUCCESS;
    if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
    if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
    if (!built) {
        return fail("sun shadow pipeline");
    }
    return true;
}

void SunShadow::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline_, nullptr);
    if (layout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, layout_, nullptr);
    if (framebuffer_ != VK_NULL_HANDLE) vkDestroyFramebuffer(device, framebuffer_, nullptr);
    if (pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device, pass_, nullptr);
    if (view_ != VK_NULL_HANDLE) vkDestroyImageView(device, view_, nullptr);
    if (image_ != VK_NULL_HANDLE) vmaDestroyImage(context_->allocator(), image_, allocation_);
    params_.destroy();
    pipeline_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
    framebuffer_ = VK_NULL_HANDLE;
    pass_ = VK_NULL_HANDLE;
    view_ = VK_NULL_HANDLE;
    image_ = VK_NULL_HANDLE;
    context_ = nullptr;
}

void SunShadow::record(VkCommandBuffer cmd, VulkanRenderDevice& device, const float camera[3],
                       const float sun[3], float rows[12]) {
    // The map follows the sun in steps, not every frame. Turning it a hair each frame
    // redraws every shadow edge against a slightly turned texel grid, and the shafts
    // bounce. Between steps the map is the same as with the day cycle frozen.
    // A quarter degree is about 0.8 seconds of the default twenty-minute day.
    // The cycle's sun orbits in the x-y plane (DayNightCycle::get_sun_direction).
    constexpr double kSunStep = 0.25 * 3.14159265358979323846 / 180.0;
    const double angle =
        std::round(std::atan2(double(sun[1]), double(sun[0])) / kSunStep) * kSunStep;
    // The sun looks down -sun. x and y span the map.
    const double z[3] = {-std::cos(angle), -std::sin(angle), 0.0};
    const double up[3] = {std::fabs(z[2]) < 0.99 ? 0.0 : 1.0, 0.0,
                          std::fabs(z[2]) < 0.99 ? 1.0 : 0.0};
    double x[3] = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2],
                   up[0] * z[1] - up[1] * z[0]};
    const double x_length = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    for (double& v : x) v /= x_length;
    const double y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2],
                         z[0] * x[1] - z[1] * x[0]};
    const auto along = [&camera](const double axis[3]) {
        return axis[0] * camera[0] + axis[1] * camera[1] + axis[2] * camera[2];
    };
    // Move the map in whole texels, so shadow edges do not crawl as the camera walks.
    // Count them from a point near the camera, not the world origin: the axes turn with
    // the sun, and a grid pivoting thousands of blocks away slides under the terrain
    // every frame, which makes the shadow edges bounce.
    const double texel = 2.0 * kRadius / kSize;
    constexpr double kAnchorStep = 64.0;
    double anchor[3];
    for (int i = 0; i < 3; ++i) anchor[i] = std::floor(camera[i] / kAnchorStep) * kAnchorStep;
    const auto snapped = [&](const double axis[3]) {
        const double base = axis[0] * anchor[0] + axis[1] * anchor[1] + axis[2] * anchor[2];
        return base + std::floor((along(axis) - base) / texel) * texel;
    };
    const double cx = snapped(x);
    const double cy = snapped(y);
    const double cz = along(z);
    for (int i = 0; i < 3; ++i) {
        rows[i] = static_cast<float>(x[i] / kRadius);
        rows[4 + i] = static_cast<float>(y[i] / kRadius);
        rows[8 + i] = static_cast<float>(z[i] / kDepth);
    }
    rows[3] = static_cast<float>(-cx / kRadius);
    rows[7] = static_cast<float>(-cy / kRadius);
    rows[11] = static_cast<float>(0.5 - cz / kDepth);

    float matrix[16] = {};  // column-major
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 4; ++column) {
            matrix[column * 4 + row] = rows[row * 4 + column];
        }
    }
    matrix[15] = 1.0f;

    VkClearValue clear{};
    clear.depthStencil = {1.0f, 0};
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.renderPass = pass_;
    begin.framebuffer = framebuffer_;
    begin.renderArea.extent = {kSize, kSize};
    begin.clearValueCount = 1;
    begin.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(matrix), matrix);
    device.draw_shadow(cmd, layout_, params_, matrix);
    vkCmdEndRenderPass(cmd);
}

} // namespace vk1
