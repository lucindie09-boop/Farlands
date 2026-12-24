// The sky pass's Vulkan side. See vk_sky.hpp for what it draws and why there is no
// geometry: the colour of a sky depends only on the direction a pixel looks in.

#include "src/client/render/vk_sky.hpp"

#include "src/client/render/vk_sky_image.hpp"

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_scene.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace {

VkShaderModule load_shader(VkDevice device, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "sky: cannot open shader %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    std::vector<char> bytes;
    char buffer[4096];
    size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        bytes.insert(bytes.end(), buffer, buffer + got);
    }
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed || bytes.empty() || bytes.size() % 4 != 0) {
        std::fprintf(stderr, "sky: shader %s is unreadable or not SPIR-V\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = bytes.size();
    info.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateShaderModule failed for %s\n", path.c_str());
        return VK_NULL_HANDLE;
    }
    return module;
}

// The game's own files: `sun.png` is the sun and, as `sky_controller.hpp` uses it, the moon too;
// `north_star.png` is every star and the north star itself.
constexpr const char* kSunPath = "assets/textures/atmosphere/sun.png";
constexpr const char* kStarPath = "assets/textures/atmosphere/north_star.png";

} // namespace

bool SkyPass::create(Context& context, VkDescriptorSetLayout environment_layout,
                     const char* shader_dir) {
    context_ = &context;
    environment_layout_ = environment_layout;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "build/vk";
    const VkDevice device = context.device();

    // Set 0 is the sky's own two images -- the game's `sun_texture` and `star_texture` -- and
    // set 1 the environment the chunk pipeline binds too.
    if (!build_textures(context)) {
        std::fprintf(stderr, "sky: the sky's textures could not be built\n");
        return false;
    }

    const VkDescriptorSetLayout sets[2] = {texture_layout_, environment_layout_};
    // Three vec4s: the camera's forward, and its right and up already scaled. The fragment
    // stage reads the same block for the glow around the disc, so it needs the bit too.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    push.offset = 0;
    push.size = 48;

    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 2;
    layout_info.pSetLayouts = sets;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreatePipelineLayout failed\n");
        return false;
    }
    return build_pipeline(context.scene_pass());
}

void SkyPass::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE) {
        return;
    }
    if (stamp_.matches(pass, generation)) {
        return;
    }
    // The sky is the first pass of the frame, so a stale handle here is the first thing a
    // rebuilt pass would be asked to draw with.
    vkDestroyPipeline(context_->device(), pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (build_pipeline(pass)) {
        detail::report_scene_pass_rebuild("sky");
    }
}

bool SkyPass::build_pipeline(VkRenderPass pass) {
    const VkDevice device = context_->device();
    const VkShaderModule vert = load_shader(device, shader_dir_ + "/sky.vert.spv");
    const VkShaderModule frag = load_shader(device, shader_dir_ + "/sky.frag.spv");
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
        if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
        if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
        return false;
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

    // No vertex input at all: the triangle is built from gl_VertexIndex.
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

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
    // The scene pass's count: even a sky has to match its pass, and at 4x its gradient is the
    // one thing on screen that visibly stair-steps.
    multisample.rasterizationSamples = context_->sample_count_flag();

    // No depth at all: the sky is the background, and the world drawn after it with
    // a depth test is what decides who wins -- never the sky.
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_FALSE;
    depth.depthWriteEnable = VK_FALSE;
    depth.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    depth.stencilTestEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blend_attachment{};
    blend_attachment.blendEnable = VK_FALSE;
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
    info.renderPass = pass;
    info.subpass = 0;

    const VkResult result =
        vkCreateGraphicsPipelines(device, context_->pipeline_cache(), 1, &info, nullptr,
                                  &pipeline_);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (result != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateGraphicsPipelines failed (%d)\n",
                     static_cast<int>(result));
        return false;
    }
    stamp_.set(pass, context_->scene_pass_generation());
    return true;
}

// The sky's two images and the sampler set that carries them: set 0, binding 0 the sun and
// binding 1 the stars, at the filters the game asks for -- `filter_nearest` on the sun, the
// default on the stars -- and clamped, because a body's quad never repeats.
bool SkyPass::build_textures(Context& context) {
    const VkDevice device = context.device();
    if (!detail::upload_sky_image(context, kSunPath, sun_image_, sun_allocation_, sun_view_) ||
        !detail::upload_sky_image(context, kStarPath, star_image_, star_allocation_, star_view_)) {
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
    if (vkCreateSampler(device, &sampler_info, nullptr, &sun_sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateSampler failed\n");
        return false;
    }
    // The stars are drawn at a few pixels each and the game leaves them on the default filter,
    // which is linear: nearest would staple `north_star.png` into a hard square.
    VkSamplerCreateInfo star_info = sampler_info;
    star_info.magFilter = VK_FILTER_LINEAR;
    star_info.minFilter = VK_FILTER_LINEAR;
    if (vkCreateSampler(device, &star_info, nullptr, &star_sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateSampler (stars) failed\n");
        return false;
    }

    VkDescriptorSetLayoutBinding bindings[2]{};
    for (int i = 0; i < 2; ++i) {
        bindings[i].binding = static_cast<uint32_t>(i);
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 2;
    set_info.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &texture_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateDescriptorSetLayout failed\n");
        return false;
    }
    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = 2;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateDescriptorPool failed\n");
        return false;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &texture_layout_;
    if (vkAllocateDescriptorSets(device, &allocate, &set_) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkAllocateDescriptorSets failed\n");
        return false;
    }
    VkDescriptorImageInfo images[2]{};
    images[0].sampler = sun_sampler_;
    images[0].imageView = sun_view_;
    images[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[1].sampler = star_sampler_;
    images[1].imageView = star_view_;
    images[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet writes[2]{};
    for (int i = 0; i < 2; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
    return true;
}

void SkyPass::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    VmaAllocator allocator = context_->allocator();
    if (sun_view_ != VK_NULL_HANDLE) vkDestroyImageView(device, sun_view_, nullptr);
    if (star_view_ != VK_NULL_HANDLE) vkDestroyImageView(device, star_view_, nullptr);
    if (sun_sampler_ != VK_NULL_HANDLE) vkDestroySampler(device, sun_sampler_, nullptr);
    if (star_sampler_ != VK_NULL_HANDLE) vkDestroySampler(device, star_sampler_, nullptr);
    if (sun_image_ != VK_NULL_HANDLE) vmaDestroyImage(allocator, sun_image_, sun_allocation_);
    if (star_image_ != VK_NULL_HANDLE) vmaDestroyImage(allocator, star_image_, star_allocation_);
    if (pool_ != VK_NULL_HANDLE) vkDestroyDescriptorPool(device, pool_, nullptr);
    if (texture_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, texture_layout_, nullptr);
        texture_layout_ = VK_NULL_HANDLE;
    }
    if (pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, layout_, nullptr);
        layout_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

void SkyPass::draw(VkCommandBuffer cmd, const detail::Camera& camera, VkExtent2D extent,
                   VkDescriptorSet environment) {
    if (pipeline_ == VK_NULL_HANDLE || cmd == VK_NULL_HANDLE) {
        return;
    }
    float forward[3] = {0.0f, 0.0f, -1.0f};
    float right[3] = {1.0f, 0.0f, 0.0f};
    float up[3] = {0.0f, 1.0f, 0.0f};
    detail::camera_basis(camera, forward, right, up);

    const float aspect = extent.height > 0 ? static_cast<float>(extent.width) /
                                                 static_cast<float>(extent.height)
                                           : 1.0f;
    const float tan_half = std::tan(detail::kFieldOfViewDegrees * detail::kDegreesToRadians * 0.5f);
    struct Push {
        float forward[4];
        float right[4];
        float up[4];
    } push{};
    for (int i = 0; i < 3; ++i) {
        push.forward[i] = forward[i];
        push.right[i] = right[i] * tan_half * aspect;
        push.up[i] = up[i] * tan_half;
    }
    push.forward[3] = tan_half;

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    if (set_ != VK_NULL_HANDLE) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set_, 0,
                                nullptr);
    }
    if (environment != VK_NULL_HANDLE) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 1, 1, &environment,
                                0, nullptr);
    }
    vkCmdPushConstants(cmd, layout_,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       static_cast<uint32_t>(sizeof(push)), &push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

} // namespace vk1
