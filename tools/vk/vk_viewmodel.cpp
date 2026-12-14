#include "tools/vk/vk_viewmodel.hpp"

#include "tools/vk/vk_viewmodel_internal.hpp"

#include "core/block_types.hpp"
#include "core/viewmodel_math.hpp"
#include "tools/vk/vk_context.hpp"

#include <algorithm>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// The first-person hand. See the header for what is and is not the game's.
//
// The pose is the game's own arithmetic (`core/viewmodel_math.hpp`); this file is the
// node glue: it reads the hotbar, builds two boxes and draws them in view space.

namespace vk1 {
namespace detail {

namespace {

constexpr double kSwingSeconds = 0.225;
constexpr double kSwingPunch = 1.0;
constexpr double kSwingPlace = 0.75;
constexpr double kArmScale = 1.17;
constexpr double kBlockScale = 0.83;
// The cube's 36 vertices. A file-local array rather than a member: the header declares
// `build_cube()` but no buffer for it, and the header is not this file's to change.
float g_cube[36 * 9];

VkShaderModule load_shader(VkDevice device, const char* path) {
    std::FILE* file = std::fopen(path, "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "viewmodel: cannot open shader %s\n", path);
        return VK_NULL_HANDLE;
    }
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size <= 0) {
        std::fclose(file);
        return VK_NULL_HANDLE;
    }
    std::vector<uint32_t> code(static_cast<std::size_t>(size) / sizeof(uint32_t));
    const std::size_t read = std::fread(code.data(), 1, static_cast<std::size_t>(size), file);
    std::fclose(file);
    if (read != static_cast<std::size_t>(size)) {
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = static_cast<std::size_t>(size);
    info.pCode = code.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::fprintf(stderr, "viewmodel: vkCreateShaderModule(%s) failed\n", path);
        return VK_NULL_HANDLE;
    }
    return module;
}

// Column-major 4x4 helpers. `out = a * b`.
void multiply(float out[16], const float a[16], const float b[16]) {
    float r[16];
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[k * 4 + row] * b[column * 4 + k];
            }
            r[column * 4 + row] = sum;
        }
    }
    std::memcpy(out, r, sizeof(r));
}

void identity(float out[16]) {
    std::memset(out, 0, 16 * sizeof(float));
    out[0] = out[5] = out[10] = out[15] = 1.0f;
}

// translate * rotZ * rotY * rotX * scale, the order the game's node tree applies.
void model_matrix(float out[16], const double pos[3], const double rot_deg[3],
                  double sx, double sy, double sz) {
    const double rx = rot_deg[0] * 3.14159265358979323846 / 180.0;
    const double ry = rot_deg[1] * 3.14159265358979323846 / 180.0;
    const double rz = rot_deg[2] * 3.14159265358979323846 / 180.0;
    const double cx = std::cos(rx), sxr = std::sin(rx);
    const double cy = std::cos(ry), syr = std::sin(ry);
    const double cz = std::cos(rz), szr = std::sin(rz);

    // Rx
    const float mx[16] = {1, 0, 0, 0, 0, static_cast<float>(cx), static_cast<float>(sxr), 0,
                          0, static_cast<float>(-sxr), static_cast<float>(cx), 0, 0, 0, 0, 1};
    // Ry
    const float my[16] = {static_cast<float>(cy), 0, static_cast<float>(-syr), 0, 0, 1, 0, 0,
                          static_cast<float>(syr), 0, static_cast<float>(cy), 0, 0, 0, 0, 1};
    // Rz
    const float mz[16] = {static_cast<float>(cz), static_cast<float>(szr), 0, 0,
                          static_cast<float>(-szr), static_cast<float>(cz), 0, 0, 0, 0, 1, 0,
                          0, 0, 0, 1};
    float rot[16];
    float tmp[16];
    multiply(tmp, mz, my);
    multiply(rot, tmp, mx);

    float scale[16];
    identity(scale);
    scale[0] = static_cast<float>(sx);
    scale[5] = static_cast<float>(sy);
    scale[10] = static_cast<float>(sz);
    float scaled[16];
    multiply(scaled, rot, scale);

    identity(out);
    out[12] = static_cast<float>(pos[0]);
    out[13] = static_cast<float>(pos[1]);
    out[14] = static_cast<float>(pos[2]);
    float placed[16];
    multiply(placed, out, scaled);
    std::memcpy(out, placed, sizeof(placed));
}

// The projection V1 draws with, copied from vk_far_hole_camera.cpp: the Vulkan Y flip and
// the 0..1 depth row included.
void projection_of(float out[16], const Camera& camera, float aspect) {
    const float fov_y = kFieldOfViewDegrees * kDegreesToRadians;
    const float near_plane = 0.1f;
    const float far_plane = camera.far_plane;
    const float focal = 1.0f / std::tan(fov_y * 0.5f);
    std::memset(out, 0, 16 * sizeof(float));
    out[0] = focal / (aspect > 0.0f ? aspect : 1.0f);
    out[5] = -focal;
    out[10] = far_plane / (near_plane - far_plane);
    out[11] = -1.0f;
    out[14] = (near_plane * far_plane) / (near_plane - far_plane);
}

} // namespace

bool Viewmodel::create(Context& context, VkDescriptorSetLayout block_layout,
                       VkImageView array_view, VkSampler array_sampler, const char* shader_dir) {
    (void)block_layout;  // the hand owns its own one-binding layout: it samples one array
    context_ = &context;
    shader_dir_ = shader_dir;
    viewmodel::build_cube(g_cube);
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
    buffer_info.size = 36 * 9 * sizeof(float);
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

void Viewmodel::update(const VoxelEngine::Inventory& inventory, const Camera& camera,
                       bool grounded, double dt, double mouse_dx, double mouse_dy) {
    const int32_t id = static_cast<int32_t>(inventory.get_selected_block());
    if (id != held_id_) {
        note_swap();
        held_id_ = id;
        const auto block = static_cast<VoxelEngine::BlockID>(id);
        const auto& definition = VoxelEngine::BlockRegistry::get_instance().get_block(block);
        layers_[0] = definition.texture_indices[2];  // top
        layers_[1] = definition.texture_indices[0];  // side (+X)
        layers_[2] = definition.texture_indices[3];  // bottom
        std::printf("[v1] viewmodel: holding %d, layers top %d side %d bottom %d\n", id,
                    layers_[0], layers_[1], layers_[2]);
        // The pose the item names: the game matches it by name, and ITEM2 and ITEM3 lower the
        // seat's Z term by 90 and 40 degrees, which is what this hand reads.
        pose_ = VoxelEngine::pose_name(poses_.pose_for_id(block));
        std::printf("[v1] viewmodel: pose %s\n", pose_[0] != '\0' ? pose_ : "none");
        std::fflush(stdout);
        // The held item's own light: a torch in the hand is not a dark torch.
        glow_ = definition.light_level > 0
                    ? static_cast<float>(definition.light_level) / 15.0f
                    : 0.0f;
        if (glow_ > 0.0f) {
            std::printf("[v1] viewmodel: the held block gives light %d/15\n",
                        static_cast<int>(definition.light_level));
            std::fflush(stdout);
        }
    }

    swing_ = std::max(0.0, swing_ - dt / kSwingSeconds);
    swing_place_ = std::max(0.0, swing_place_ - dt / kSwingSeconds);
    step_equip(dt);

    const double eye[3] = {camera.x, camera.y, camera.z};
    const VoxelEngine::BobResult bob = VoxelEngine::step_walk_bob(
        dt, eye, last_pos_, has_last_pos_, grounded, walk_dist_, bob_);
    walk_dist_ = bob.walk_dist;
    bob_ = bob.bob;
    std::memcpy(last_pos_, bob.last_pos, sizeof(last_pos_));
    has_last_pos_ = bob.has_last_pos;
    for (int i = 0; i < 3; ++i) {
        bob_offset_[i] = bob.offset[i];
    }

    VoxelEngine::step_sway(dt, mouse_dx, mouse_dy, sway_, sway_);

    VoxelEngine::SwingPose pose;
    const double peak_rot[3] = {10.0, 30.0, -5.0};
    const double peak_pos[3] = {0.1, 0.19, -1.59};
    VoxelEngine::compute_swing_pose(swing_, swing_place_, kSwingPunch, equip_, is_swapping_,
                                    arm_rest_rot_[0], arm_rest_rot_[1], arm_rest_rot_[2],
                                    arm_rest_pos_[0], arm_rest_pos_[1], arm_rest_pos_[2],
                                    bob_offset_, peak_rot, peak_pos, pose);
    for (int i = 0; i < 3; ++i) {
        arm_rot_[i] = pose.arm_rot[i];
        arm_pos_[i] = pose.arm_pos[i];
    }
    equip_offset_ = pose.hand_bob_pos[1];

    held_transform(pose.swing_s, pose.swing_angle);
}

void Viewmodel::punch() {
    swing_ = 1.0;
    // The HUD half's numbers: the arm's pose at the stroke's start, as the panel shows them.
    std::printf("[v1] viewmodel: swing 1.00, arm %.1f,%.1f,%.1f, hand %.2f,%.2f,%.2f\n",
                arm_rot_[0], arm_rot_[1], arm_rot_[2], arm_pos_[0], arm_pos_[1], arm_pos_[2]);
    std::fflush(stdout);
}

void Viewmodel::place() { swing_place_ = 1.0; }

void Viewmodel::set_hurt(float amount) {
    hurt_ = std::clamp(amount, 0.0f, 1.0f);
    if (hurt_ <= 0.0f) {
        hurt_reported_ = false;
    }
}

void Viewmodel::draw(VkCommandBuffer cmd, VkExtent2D extent, const Camera& camera,
                     VkRenderPass pass) {
    // Third person shows the body, not the hand: the game hides its viewmodel in that view.
    if (context_ == nullptr || held_id_ <= 0 || cmd == VK_NULL_HANDLE ||
        camera.third_person_view != 0) {
        return;
    }
    const VkDevice device = context_->device();
    // The hand's hurt shake: a small dip and a tilt, taken from the window the hurt edge reads.
    const double shake = static_cast<double>(hurt_);
    if (shake > 0.0 && !hurt_reported_) {
        hurt_reported_ = true;
        std::printf("[v1] viewmodel: hurt shake %.2f, arm tilt %.1f degrees\n", shake,
                    shake * 10.0);
        std::fflush(stdout);
    }
    if (pipeline_ != VK_NULL_HANDLE && built_pass_ != pass) {
        vkDestroyPipeline(device, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (pipeline_ == VK_NULL_HANDLE) {
        const std::string dir = shader_dir_ != nullptr ? shader_dir_ : ".";
        const VkShaderModule vert = load_shader(device, (dir + "/viewmodel.vert.spv").c_str());
        const VkShaderModule frag = load_shader(device, (dir + "/viewmodel.frag.spv").c_str());
        if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
            if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
            if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
            return;
        }
        pipeline_ = viewmodel::create_pipeline(device, layout_, pass, vert, frag,
                                               context_->sample_count_flag());
        built_pass_ = pipeline_ != VK_NULL_HANDLE ? pass : VK_NULL_HANDLE;
        vkDestroyShaderModule(device, vert, nullptr);
        vkDestroyShaderModule(device, frag, nullptr);
        if (pipeline_ == VK_NULL_HANDLE) {
            std::fprintf(stderr, "viewmodel: pipeline failed");
            std::fputc(10, stderr);
            return;
        }
    }

    const float aspect = extent.height > 0
                             ? static_cast<float>(extent.width) / extent.height : 1.0f;
    float projection[16];
    projection_of(projection, camera, aspect);

    VkViewport viewport{};
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.maxDepth = 1.0f;
    VkRect2D scissor{};
    scissor.extent = extent;
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set_, 0,
                            nullptr);
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &buffer_, &offset);

    Push push{};
    for (int channel = 0; channel < 3; ++channel) {
        push.light[channel] = std::max(eye_light_[channel], glow_);
    }
    push.light[3] = 1.0f;
    // The world's finishing, which the fragment stage applies after the face shade.
    for (int channel = 0; channel < 3; ++channel) push.finish[channel] = grade_[channel];

    // The game's hand lives under a viewmodel camera of its own; V1 draws with the world camera,
    // so the game's offsets are mapped into a hand-sized box in front of the eye. The motion is
    // still the game's: only the frame it is expressed in changes.
    const double block[3] = {0.42 + block_pos_[0] * 0.2 - shake * 0.02,
                             -0.18 + block_pos_[1] * 0.2 + shake * 0.01 +
                                 (equip_offset_ + 0.25) * 0.2,
                             -0.85 + block_pos_[2] * 0.2};
    const double arm[3] = {0.48 + (arm_pos_[0] - 1.41) * 0.2 + shake * 0.01,
                           -0.38 + (arm_pos_[1] + 0.1) * 0.2 - shake * 0.02 +
                               (equip_offset_ + 0.25) * 0.2,
                           -0.70 + (arm_pos_[2] + 1.59) * 0.2};
    const double arm_rot[3] = {arm_rot_[0] + shake * 10.0, arm_rot_[1], arm_rot_[2]};
    // The arm first: the block is nearer the eye and must win where they overlap.
    float model[16];
    model_matrix(model, arm, arm_rot, 0.12, 0.12, 0.42);
    multiply(push.mvp, projection, model);
    // The arm's own colour: the game's arm wears the player's skin, so the tone rides in the
    // three slots the block's layers use, which the fragment stage reads when `flags.w` is 0.
    for (int channel = 0; channel < 3; ++channel) push.flags[channel] = arm_tone_[channel];
    push.flags[3] = 0.0f;
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(Push), &push);
    vkCmdDraw(cmd, 36, 1, 0, 0);

    // The swap draws the art it is leaving for the first half of the 0.25 s, as the game does.
    const int32_t* drawn = (is_swapping_ && equip_ < 0.5) ? prev_layers_ : layers_;
    push.flags[0] = static_cast<float>(drawn[0]);
    push.flags[1] = static_cast<float>(drawn[1]);
    push.flags[2] = static_cast<float>(drawn[2]);
    push.flags[3] = 1.0f;
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(Push), &push);
    // The held block's own boxes, not one cube for every shape: a slab is the half-height box
    // `block_shapes.json` gives it, drawn in the hand's own frame.
    const int32_t shown = (is_swapping_ && equip_ < 0.5) ? prev_held_id_ : held_id_;
    const VoxelEngine::BlockType& type = VoxelEngine::BlockRegistry::get_instance().get_block(
        static_cast<VoxelEngine::BlockID>(shown));
    const std::vector<VoxelEngine::BlockAABB> boxes = type.get_collision_boxes();
    if (boxes.empty()) {
        model_matrix(model, block, block_rot_, 0.12, 0.12, 0.12);
        multiply(push.mvp, projection, model);
        vkCmdPushConstants(cmd, layout_,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof(Push), &push);
        vkCmdDraw(cmd, 36, 1, 0, 0);
    } else {
        for (const VoxelEngine::BlockAABB& box : boxes) {
            const double centre[3] = {
                block[0] + ((box.min[0] + box.max[0]) * 0.5 - 0.5) * 0.12,
                block[1] + ((box.min[1] + box.max[1]) * 0.5 - 0.5) * 0.12,
                block[2] + ((box.min[2] + box.max[2]) * 0.5 - 0.5) * 0.12};
            model_matrix(model, centre, block_rot_, (box.max[0] - box.min[0]) * 0.12,
                         (box.max[1] - box.min[1]) * 0.12, (box.max[2] - box.min[2]) * 0.12);
            multiply(push.mvp, projection, model);
            vkCmdPushConstants(cmd, layout_,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof(Push), &push);
            vkCmdDraw(cmd, 36, 1, 0, 0);
        }
    }
}

} // namespace detail
} // namespace vk1
