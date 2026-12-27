// The overlay's Vulkan side: one pipeline, one host-visible vertex buffer rebuilt each
// frame, and the two draws that put the selected block's outline and the reticle on
// top of the world.
//
// The geometry is not this file's: see vk_overlay.hpp for where the box and the
// crosshair come from. Binding the game's own builders here is what makes the outline
// of a slab thin and the outline of a full block a cube without a second rule.

#include "src/client/render/vk_overlay.hpp"

#include "core/mining_progress.hpp"
#include "render/block_outline_mesh.hpp"
#include "render/crosshair_shape.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_overlay_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>

namespace vk1 {
namespace {

// The unit cell's six faces, which the fill row tints. The outline's own mesh is the
// edges only, so a fill needs its own triangles: two per face, 36 vertices.
constexpr float kFillFacePositions[] = {
    0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f,  1.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f,  1.0f, 1.0f, 0.0f,  1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f,  1.0f, 0.0f, 1.0f,  1.0f, 1.0f, 1.0f,
    0.0f, 0.0f, 1.0f,  1.0f, 1.0f, 1.0f,  0.0f, 1.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f,  0.0f, 1.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 1.0f,  0.0f, 1.0f, 0.0f,
    1.0f, 0.0f, 0.0f,  1.0f, 1.0f, 0.0f,  1.0f, 1.0f, 1.0f,
    1.0f, 0.0f, 0.0f,  1.0f, 1.0f, 1.0f,  1.0f, 0.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  1.0f, 0.0f, 0.0f,  1.0f, 0.0f, 1.0f,
    0.0f, 0.0f, 0.0f,  1.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f,
    0.0f, 1.0f, 0.0f,  0.0f, 1.0f, 1.0f,  1.0f, 1.0f, 1.0f,
    0.0f, 1.0f, 0.0f,  1.0f, 1.0f, 1.0f,  1.0f, 1.0f, 0.0f,
};

} // namespace

bool Overlay::create(Context& context, const char* shader_dir) {
    context_ = &context;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "build/vk";
    const VkDevice device = context.device();

    // The same 64-byte matrix push constant the chunk pipeline takes: the driver
    // already builds one view-projection per frame, and a second uniform mechanism for
    // two boxes would be a second thing to keep in step.
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push.offset = 0;
    push.size = 64;

    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 0;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vkCreatePipelineLayout failed\n");
        return false;
    }
    if (!build_pipelines(context.scene_pass())) {
        return false;
    }

    // The whole cell's outline, once: the game's own outline builder decides its geometry,
    // and `set_outline_shape` rebuilds it from the aimed block's resolved boxes each time
    // the set changes. The fill's six faces are a unit cube of triangles, scaled to the
    // shape's fill bounds when they are pushed, which no builder in the tree owns.
    rebuild_outline_shape_();
    if (cube_positions_.empty() || cube_indices_.empty()) {
        std::fprintf(stderr, "overlay: the block outline came out empty\n");
        return false;
    }
    fill_positions_.assign(std::begin(kFillFacePositions), std::end(kFillFacePositions));
    fill_indices_.resize(fill_positions_.size() / 3);
    for (size_t i = 0; i < fill_indices_.size(); ++i) {
        fill_indices_[i] = static_cast<uint32_t>(i);
    }

    // The break's ten stages, from the game's own crack pictures. A picture that is not
    // on disk leaves its stage empty and says so; the outline above still works.
    const int32_t crack_stages = overlay_crack::load(crack_positions_, crack_indices_);
    std::printf("[v1] overlay: %d of %d crack stages from assets/textures/animated\n",
                crack_stages, VoxelEngine::kBreakStages);
    std::fflush(stdout);
    return true;
}

void Overlay::rebuild_outline_shape_() {
    // The shape the outline and the fill are built from: the aimed block's resolved
    // boxes, or the whole cell when none were handed. The game's own outline builder
    // makes the edges, and the fill is the union of the boxes, padded by 0.001.
    built_outline_thickness_ = settings_.outline_thickness;
    std::vector<VoxelEngine::OutlineBox> shape;
    const int32_t boxes = static_cast<int32_t>(built_boxes_.size() / 6);
    for (int32_t i = 0; i < boxes; ++i) {
        const float* b = &built_boxes_[static_cast<std::size_t>(i) * 6u];
        shape.push_back(VoxelEngine::OutlineBox{{b[0], b[1], b[2]}, {b[3], b[4], b[5]}});
    }
    if (shape.empty()) {
        shape.push_back(VoxelEngine::OutlineBox{{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}});
    }
    const VoxelEngine::OutlineMeshData mesh =
        VoxelEngine::build_outline_mesh(shape, settings_.outline_thickness);
    cube_positions_ = mesh.verts;
    cube_indices_ = mesh.indices;
    float center[3] = {0.5f, 0.5f, 0.5f};
    float size[3] = {1.0f, 1.0f, 1.0f};
    VoxelEngine::outline_fill_bounds(shape, center, size);
    for (int32_t k = 0; k < 3; ++k) {
        fill_lo_[k] = center[k] - size[k] * 0.5f - 0.0005f;
        fill_hi_[k] = center[k] + size[k] * 0.5f + 0.0005f;
    }
}

void Overlay::sync_scene_pass(VkRenderPass pass, uint64_t generation) {
    if (context_ == nullptr || pipeline_ == VK_NULL_HANDLE) {
        return;
    }
    if (stamp_.matches(pass, generation)) {
        return;
    }
    // Both of this class's pipelines name the pass; the geometry, the buffer and the layout do
    // not, so the two objects are all that is rebuilt.
    const VkDevice device = context_->device();
    vkDestroyPipeline(device, pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    if (solid_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, solid_pipeline_, nullptr);
        solid_pipeline_ = VK_NULL_HANDLE;
    }
    if (path_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, path_pipeline_, nullptr);
        path_pipeline_ = VK_NULL_HANDLE;
    }
    if (build_pipelines(pass)) {
        detail::report_scene_pass_rebuild("overlay");
    }
}

void Overlay::add_box_outline(const farlands::Vec3& min, const farlands::Vec3& max,
                              const float colour[3], float thickness) {
    const float t = thickness > 0.0f ? thickness : 0.02f;
    // The vertex is position xyz then colour rgba, the format the pipeline reads.
    const auto push = [this, colour](const farlands::Vec3& p) {
        verts_.push_back(p.x);
        verts_.push_back(p.y);
        verts_.push_back(p.z);
        verts_.push_back(colour[0]);
        verts_.push_back(colour[1]);
        verts_.push_back(colour[2]);
        verts_.push_back(1.0f);
    };
    // One quad as two triangles, in the same vertex format `add_triangle` writes.
    const auto quad = [this, &push](const farlands::Vec3& a, const farlands::Vec3& b,
                                    const farlands::Vec3& c, const farlands::Vec3& d) {
        const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
        push(a);
        push(b);
        push(c);
        push(d);
        indices_.push_back(base);
        indices_.push_back(base + 1);
        indices_.push_back(base + 2);
        indices_.push_back(base);
        indices_.push_back(base + 2);
        indices_.push_back(base + 3);
    };
    // The eight corners, then the twelve edges. An edge along one axis is drawn as two quads in
    // the two planes that contain it, so a box seen from any side has a line on it.
    const float xs[2] = {min.x, max.x};
    const float ys[2] = {min.y, max.y};
    const float zs[2] = {min.z, max.z};
    for (int32_t i = 0; i < 2; ++i) {
        for (int32_t j = 0; j < 2; ++j) {
            // Along x: at (y = ys[i], z = zs[j]).
            quad(farlands::Vec3{min.x, ys[i] - t, zs[j] - t},
                 farlands::Vec3{max.x, ys[i] - t, zs[j] - t},
                 farlands::Vec3{max.x, ys[i] + t, zs[j] + t},
                 farlands::Vec3{min.x, ys[i] + t, zs[j] + t});
            // Along y: at (x = xs[i], z = zs[j]).
            quad(farlands::Vec3{xs[i] - t, min.y, zs[j] - t},
                 farlands::Vec3{xs[i] - t, max.y, zs[j] - t},
                 farlands::Vec3{xs[i] + t, max.y, zs[j] + t},
                 farlands::Vec3{xs[i] + t, min.y, zs[j] + t});
            // Along z: at (x = xs[i], y = ys[j]).
            quad(farlands::Vec3{xs[i] - t, ys[j] - t, min.z},
                 farlands::Vec3{xs[i] - t, ys[j] - t, max.z},
                 farlands::Vec3{xs[i] + t, ys[j] + t, max.z},
                 farlands::Vec3{xs[i] + t, ys[j] + t, min.z});
        }
    }
}

void Overlay::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), buffer_[slot], allocation_[slot]);
            buffer_[slot] = VK_NULL_HANDLE;
            allocation_[slot] = VK_NULL_HANDLE;
            capacity_[slot] = 0;
            mapped_[slot] = nullptr;
        }
    }
    if (pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (solid_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, solid_pipeline_, nullptr);
        solid_pipeline_ = VK_NULL_HANDLE;
    }
    if (path_pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, path_pipeline_, nullptr);
        path_pipeline_ = VK_NULL_HANDLE;
    }
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (path_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), path_buffer_[slot], path_allocation_[slot]);
            path_buffer_[slot] = VK_NULL_HANDLE;
            path_allocation_[slot] = VK_NULL_HANDLE;
            path_capacity_[slot] = 0;
        }
    }
    if (layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, layout_, nullptr);
        layout_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

bool Overlay::ensure_capacity(VkDeviceSize bytes) {
    // The slot this frame records into: its buffer's previous GPU use is two frames back,
    // already waited on, so growing it here cannot race a read still in flight.
    const uint32_t slot = context_->frame_slot();
    if (buffer_[slot] != VK_NULL_HANDLE && capacity_[slot] >= bytes) {
        return true;
    }
    if (buffer_[slot] != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_[slot], allocation_[slot]);
        buffer_[slot] = VK_NULL_HANDLE;
        allocation_[slot] = VK_NULL_HANDLE;
        mapped_[slot] = nullptr;
    }
    // Rounded up so a reticle that moves by a pixel does not reallocate the buffer.
    const VkDeviceSize size = (bytes + 4095) & ~VkDeviceSize(4095);

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    // Mapped once for the run: `record` writes into the returned pointer directly. The memory is
    // host-visible but still not promised coherent, so the frame flushes the range it wrote.
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                            VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo created{};
    if (vmaCreateBuffer(context_->allocator(), &buffer_info, &allocation_info,
                        &buffer_[slot], &allocation_[slot], &created) != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vmaCreateBuffer(%llu) failed\n",
                     static_cast<unsigned long long>(size));
        buffer_[slot] = VK_NULL_HANDLE;
        allocation_[slot] = VK_NULL_HANDLE;
        return false;
    }
    mapped_[slot] = created.pMappedData;
    capacity_[slot] = size;
    return true;
}

void Overlay::record(VkCommandBuffer cmd, const float view_projection[16]) {
    if (context_ == nullptr || cmd == VK_NULL_HANDLE ||
        (pipeline_ == VK_NULL_HANDLE && path_pipeline_ == VK_NULL_HANDLE)) {
        return;
    }
    if (!verts_.empty()) {
        const VkDeviceSize vertex_bytes =
            static_cast<VkDeviceSize>(verts_.size() * sizeof(float));
        const VkDeviceSize index_bytes =
            static_cast<VkDeviceSize>(indices_.size() * sizeof(uint32_t));
        bool uploaded = false;
        const uint32_t slot = context_->frame_slot();
        if (ensure_capacity(vertex_bytes + index_bytes)) {
            // Two frames in flight, and `begin_frame` waited on both slots' fences: the slot
            // this frame owns was last read by the GPU two frames ago, so nothing is reading
            // its buffer while it is rewritten here. It stays mapped (`ensure_capacity`),
            // so the frame writes into the pointer and flushes just what it filled: the
            // whole-buffer flush this used to do invalidated every byte ever staged, every
            // frame.
            void* mapped = mapped_[slot];
            bool unmap = false;
            if (mapped == nullptr &&
                vmaMapMemory(context_->allocator(), allocation_[slot], &mapped) == VK_SUCCESS) {
                unmap = true;
            }
            if (mapped != nullptr) {
                std::memcpy(mapped, verts_.data(), static_cast<size_t>(vertex_bytes));
                if (index_bytes > 0) {
                    std::memcpy(static_cast<char*>(mapped) + vertex_bytes, indices_.data(),
                                static_cast<size_t>(index_bytes));
                }
                // The allocation is host-visible but not promised coherent: a frame the GPU
                // reads before the writes have reached memory is a frame of old triangles.
                vmaFlushAllocation(context_->allocator(), allocation_[slot], 0,
                                   vertex_bytes + index_bytes);
                if (unmap) vmaUnmapMemory(context_->allocator(), allocation_[slot]);
                uploaded = true;

                if (pipeline_ != VK_NULL_HANDLE) {
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
                    const VkDeviceSize offset = 0;
                    vkCmdBindVertexBuffers(cmd, 0, 1, &buffer_[slot], &offset);

                    if (!indices_.empty()) {
                        vkCmdBindIndexBuffer(cmd, buffer_[slot], vertex_bytes,
                                             VK_INDEX_TYPE_UINT32);
                        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 64,
                                           view_projection);
                        // Three runs: the marks before the solids, the solids themselves (which
                        // write depth), and the marks after them.
                        const uint32_t solid_end = solid_first_ + solid_count_;
                        const auto draw_run = [&](VkPipeline pipeline, uint32_t first,
                                                  uint32_t count) {
                            if (count == 0) return;
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                            vkCmdDrawIndexed(cmd, count, 1, first, 0, 0);
                        };
                        draw_run(pipeline_, 0, solid_first_);
                        draw_run(solid_pipeline_, solid_first_, solid_count_);
                        draw_run(pipeline_, solid_end,
                                 static_cast<uint32_t>(indices_.size()) - solid_end);
                    }
                }
            }
        }
        // The next frame starts from an empty list; what was uploaded is drawn once. A failed
        // upload keeps the marks for the next frame, as it always did.
        if (uploaded) {
            verts_.clear();
            indices_.clear();
            solid_first_ = 0;
            solid_count_ = 0;
        }
    }
    // The path markers last, on their own buffer and pipeline: additive and depth-free, so
    // they read over the world whatever the terrain did to the depth buffer.
    record_path_markers(cmd, view_projection);
}

} // namespace vk1
