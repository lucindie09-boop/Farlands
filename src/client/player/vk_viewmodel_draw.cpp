// The hand's Vulkan draw: the pipelines, the projection and the frame's two meshes.
// Split from `vk_viewmodel.cpp` at the line cap; `update` keeps the pose state there.

#include "src/client/player/vk_viewmodel.hpp"

#include "src/client/player/vk_viewmodel_internal.hpp"
#include "src/client/player/vk_viewmodel_rig.hpp"

#include "core/item_registry.hpp"
#include "src/client/base/vk_item_art.hpp"
#include "src/client/render/vk_context.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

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

// The projection V1 draws with, matching vk_far_hole_camera.cpp: the Vulkan Y flip and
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

// Grow the held-mesh buffer until it fits `bytes`, recreating it host-visible the
// same way `create` made it. Called only when a sprite or shaped mesh outgrows the
// last one -- item art is small, so this is a cold path.
bool ensure_mesh_capacity(Context& context, VkBuffer& buffer, VmaAllocation& allocation,
                          VkDeviceSize& capacity, VkDeviceSize bytes) {
    if (bytes <= capacity && buffer != VK_NULL_HANDLE) return true;
    const VkDevice device = context.device();
    if (buffer != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context.allocator(), buffer, allocation);
        buffer = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
        capacity = 0;
    }
    VkDeviceSize size = capacity > 0 ? capacity : static_cast<VkDeviceSize>(256) * 1024u;
    while (size < bytes) size *= 2;
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo alloc_info{};
    alloc_info.usage = VMA_MEMORY_USAGE_AUTO;
    alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context.allocator(), &info, &alloc_info, &buffer, &allocation,
                        nullptr) != VK_SUCCESS) {
        return false;
    }
    capacity = size;
    (void)device;
    return true;
}

} // namespace

void Viewmodel::draw(VkCommandBuffer cmd, VkExtent2D extent, const Camera& camera,
                     VkRenderPass pass, VkDescriptorSet environment) {
    // Third person shows the body, not the hand. An empty hand still draws -- it is the
    // bare arm, the only thing there is to draw.
    if (context_ == nullptr || cmd == VK_NULL_HANDLE ||
        camera.third_person_view != 0) {
        return;
    }
    // Inside the frame window: this slot's fence was waited in `begin_frame`, so its
    // retired skins may be freed and its descriptor set repaired before anything binds.
    const uint32_t slot = context_->frame_slot() % Context::kFrameSlots;
    prepare_frame_slot(slot);
    const VkDevice device = context_->device();
    // The hand's hurt shake: a small dip and a tilt, taken from the window the hurt edge reads.
    const double shake = static_cast<double>(hurt_);
    if (shake > 0.0 && !hurt_reported_) {
        hurt_reported_ = true;
        std::printf("[v1] viewmodel: hurt shake %.2f, arm tilt %.1f degrees\n", shake,
                    shake * 10.0);
        std::fflush(stdout);
    }
    // Both pipelines, rebuilt with the pass the same way the one used to be.
    if (pipeline_ != VK_NULL_HANDLE && built_pass_ != pass) {
        vkDestroyPipeline(device, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (pipeline_held_ != VK_NULL_HANDLE && held_pass_ != pass) {
        vkDestroyPipeline(device, pipeline_held_, nullptr);
        pipeline_held_ = VK_NULL_HANDLE;
    }
    if (pipeline_ == VK_NULL_HANDLE || pipeline_held_ == VK_NULL_HANDLE) {
        const std::string dir = shader_dir_ != nullptr ? shader_dir_ : ".";
        const VkShaderModule vert = load_shader(device, (dir + "/viewmodel.vert.spv").c_str());
        const VkShaderModule frag = load_shader(device, (dir + "/viewmodel.frag.spv").c_str());
        if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE) {
            if (vert != VK_NULL_HANDLE) vkDestroyShaderModule(device, vert, nullptr);
            if (frag != VK_NULL_HANDLE) vkDestroyShaderModule(device, frag, nullptr);
            return;
        }
        if (pipeline_ == VK_NULL_HANDLE) {
            // The arm's pipeline culls back faces: without it the box's far-side
            // triangles paint over the near ones -- no depth test -- and the arm reads
            // as a hollow shell.
            pipeline_ = viewmodel::create_pipeline(
                device, context_->pipeline_cache(), layout_, pass, vert, frag,
                context_->sample_count_flag(), false, VK_CULL_MODE_BACK_BIT);
            built_pass_ = pipeline_ != VK_NULL_HANDLE ? pass : VK_NULL_HANDLE;
        }
        if (pipeline_held_ == VK_NULL_HANDLE) {
            // The held mesh keeps every face: its sprites and shaped boxes were wound for
            // this pipeline, and a wrong cull would drop them whole.
            pipeline_held_ = viewmodel::create_pipeline(
                device, context_->pipeline_cache(), layout_, pass, vert, frag,
                context_->sample_count_flag(), true, VK_CULL_MODE_NONE);
            held_pass_ = pipeline_held_ != VK_NULL_HANDLE ? pass : VK_NULL_HANDLE;
        }
        vkDestroyShaderModule(device, vert, nullptr);
        vkDestroyShaderModule(device, frag, nullptr);
        if (pipeline_ == VK_NULL_HANDLE || pipeline_held_ == VK_NULL_HANDLE) {
            std::fprintf(stderr, "viewmodel: pipeline failed");
            std::fputc(10, stderr);
            return;
        }
    }

    const float aspect = extent.height > 0
                             ? static_cast<float>(extent.width) / extent.height : 1.0f;
    float projection[16];
    projection_of(projection, camera, aspect);

    // The frame uniforms, written once a draw into this slot's own buffer: the eased
    // cell light and the camera basis. The fragment stage rebuilds the hand's
    // world position from the view-space vertex with them, which is what the player
    // glow and the entity lights measure their falloff against.
    write_frame_uniforms(slot, camera);
    const VkDescriptorSet sets[2] = {set_[slot], environment};

    VkViewport viewport{};
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.maxDepth = 1.0f;
    VkRect2D scissor{};
    scissor.extent = extent;
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    // The pose the node chain is fed: everything `update` keeps, in the rig's own
    // units and order (`vk_viewmodel_rig.hpp`).
    const bool shown_prev = is_swapping_ && equip_ < 0.5;
    const int32_t shown = shown_prev ? prev_held_id_ : held_id_;
    const bool shown_is_item = shown_prev ? prev_held_is_item_ : held_is_item_;
    viewmodel_rig::HandPose pose{};
    pose.bob_pos[0] = bob_offset_[0];
    pose.bob_pos[1] = equip_offset_;
    pose.bob_pos[2] = bob_offset_[2];
    constexpr double kPi = 3.14159265358979323846;
    for (int i = 0; i < 3; ++i) {
        pose.bob_rot[i] = sway_[i] + bob_rot_[i] * kPi / 180.0;
        pose.arm_pos[i] = arm_pos_[i];
        pose.arm_rot_deg[i] = arm_rot_[i];
        pose.arm_shoulder[i] = arm_rest_pos_[i];
        pose.item_pos[i] = block_pos_[i];
        pose.item_rot_deg[i] = block_rot_[i];
    }
    pose.item_scale = shown_is_item ? item_scale_ : block_scale_;
    pose.arm_scale = arm_scale_;

    Push push{};

    // The arm's depth rule: no depth test, so a wall cannot clip the hand. It shows only
    // for an empty hand, so a held block or item replaces it rather than sharing the
    // frame.
    viewmodel_rig::Mat4 model;
    if (shown <= 0) {
        viewmodel_rig::arm_model_matrix(model, pose);
        float arm_mvp[16];
        viewmodel_rig::mat_multiply(arm_mvp, projection, model);
        std::memcpy(push.mvp, arm_mvp, sizeof(arm_mvp));
        for (int channel = 0; channel < 3; ++channel) push.flags[channel] = arm_tone_[channel];
        const bool arm_skin = skin_ready_ && skin_view_ != VK_NULL_HANDLE;
        push.flags[3] = arm_skin ? 2.0f : 0.0f;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 2, sets, 0,
                                nullptr);
        const VkDeviceSize arm_offset =
            static_cast<VkDeviceSize>(36) * 9u * sizeof(float);
        vkCmdBindVertexBuffers(cmd, 0, 1, &buffer_, &arm_offset);
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(Push), &push);
        if (arm_skin && !arm_skin_reported_) {
            arm_skin_reported_ = true;
            std::printf("[v1] viewmodel: arm skin %dx%d on the glb arm\n", skin_width_,
                        skin_height_);
            std::fflush(stdout);
        }
        vkCmdDraw(cmd, arm_vertex_count_, 1, 0, 0);
    }

    if (shown <= 0) return;

    // The held thing, depth-tested against the world. The swap draws the art it is
    // leaving for the first half of the 0.25 s equip.
    // A sheet item's draw progress picks the cell: the atlas carries every cell as its
    // own layer and each cell extrudes to its own mesh, so the frame is both the layer
    // index and the vertex buffer's key.
    int32_t held_frame = 0;
    int32_t item_layer = -1;
    if (shown_is_item) {
        const VoxelEngine::ItemSheet* sheet =
            VoxelEngine::ItemRegistry::get_instance().get_item_sheet(
                static_cast<VoxelEngine::BlockID>(shown));
        if (sheet != nullptr && sheet->columns * sheet->rows > 1) {
            const int32_t cells = sheet->columns * sheet->rows;
            held_frame = std::min(cells - 1,
                                  static_cast<int32_t>(item_draw_ * cells));
            item_layer = item_art::layer_for_item_frame(shown, held_frame);
        }
    }
    // Tools turn about their handle and upright art (ITEM2) about the vertical. The
    // rods (ITEM3) already face the right way.
    const char* shown_pose = shown_prev ? prev_pose_ : pose_;
    const viewmodel_rig::SpriteTurn turn =
        std::strcmp(shown_pose, "ITEM3") == 0   ? viewmodel_rig::SpriteTurn::kNone
        : std::strcmp(shown_pose, "ITEM2") == 0 ? viewmodel_rig::SpriteTurn::kUpright
                                                : viewmodel_rig::SpriteTurn::kHandle;
    const std::vector<float>* held = shown_is_item
                                         ? viewmodel_rig::item_vertices(shown, held_frame, turn)
                                         : viewmodel_rig::shaped_vertices(shown);
    const bool held_is_mesh = held != nullptr;

    const int32_t* drawn = shown_prev ? prev_layers_ : layers_;
    push.flags[0] = item_layer >= 0 ? static_cast<float>(item_layer)
                                    : static_cast<float>(drawn[0]);
    push.flags[1] = item_layer >= 0 ? static_cast<float>(item_layer)
                                    : static_cast<float>(drawn[1]);
    push.flags[2] = item_layer >= 0 ? static_cast<float>(item_layer)
                                    : static_cast<float>(drawn[2]);
    // The draw mode the fragment stage reads: 1 an item sprite, alpha-scissored at 0.5;
    // 3 a block's layers, opaque. The draw mode is the only difference between the two.
    push.flags[3] = shown_is_item ? 1.0f : 3.0f;

    viewmodel_rig::item_model_matrix(model, pose);
    float held_mvp[16];
    viewmodel_rig::mat_multiply(held_mvp, projection, model);
    std::memcpy(push.mvp, held_mvp, sizeof(held_mvp));
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_held_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 2, sets, 0,
                            nullptr);
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(Push), &push);

    if (held_is_mesh) {
        // Upload the mesh when the drawn id changes; the sprite and the shaped boxes
        // are far too big for the cube-and-arm buffer. A failed upload draws the cube
        // below rather than nothing, and the previous id's mesh is not left behind.
        if (mesh_held_id_[slot] != shown || mesh_held_is_item_[slot] != shown_is_item ||
            mesh_held_frame_[slot] != held_frame) {
            mesh_draw_count_[slot] = 0;
            const std::size_t floats = held->size();
            const VkDeviceSize bytes = static_cast<VkDeviceSize>(floats) * sizeof(float);
            if (ensure_mesh_capacity(*context_, mesh_buffer_[slot], mesh_allocation_[slot],
                                     mesh_capacity_[slot], bytes)) {
                void* mapped = nullptr;
                if (vmaMapMemory(context_->allocator(), mesh_allocation_[slot], &mapped)
                    == VK_SUCCESS) {
                    std::memcpy(mapped, held->data(), static_cast<std::size_t>(bytes));
                    vmaUnmapMemory(context_->allocator(), mesh_allocation_[slot]);
                    mesh_held_id_[slot] = shown;
                    mesh_held_is_item_[slot] = shown_is_item;
                    mesh_held_frame_[slot] = held_frame;
                    mesh_draw_count_[slot] = static_cast<int32_t>(floats / 9);
                    static int32_t reported = 0;
                    if (reported < 8) {
                        ++reported;
                        std::printf("[v1] viewmodel: held mesh id %d (%s), %d vertices\n",
                                    shown, shown_is_item ? "item" : "block",
                                    mesh_draw_count_[slot]);
                        std::fflush(stdout);
                    }
                }
            }
        }
        if (mesh_draw_count_[slot] > 0 && mesh_buffer_[slot] != VK_NULL_HANDLE) {
            const VkDeviceSize zero = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &mesh_buffer_[slot], &zero);
            vkCmdDraw(cmd, mesh_draw_count_[slot], 1, 0, 0);
            return;
        }
    }

    // A full cube: the unit box, the same one the arm fallback uses, with the side
    // texture on every face.
    const VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &buffer_, &zero);
    vkCmdDraw(cmd, 36, 1, 0, 0);
}

} // namespace detail
} // namespace vk1
