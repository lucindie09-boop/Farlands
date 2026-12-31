#include "src/client/render/vk_heightfield.hpp"

#include "core/block_types.hpp"
#include "core/block_types_registry.hpp"
#include "core/chunk_data.hpp"
#include "core/chunk_coords.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

// -----------------------------------------------------------------------------
// See vk_heightfield.hpp for what the two textures mean. The CPU side keeps a
// per-chunk-column cache of top-opaque heights, validated by each chunk's
// edit_revision, and a shadow-height horizon rebuilt in row bands when the sun
// or the terrain moves.
// -----------------------------------------------------------------------------

namespace vk1 {
namespace detail {

namespace {

// Blocks per heightmap texel and horizon texel.
constexpr int32_t kHeightBlocks = Heightfield::kCoverage / Heightfield::kHeightTexels;   // 4
constexpr int32_t kHorizonBlocks = Heightfield::kCoverage / Heightfield::kHorizonTexels; // 8
constexpr int32_t kTexelsPerChunk = VoxelEngine::CHUNK_WIDTH / kHeightBlocks;            // 8
constexpr int32_t kHorizonStep = 8;        // metres between shadow-height samples
constexpr int32_t kHorizonDist = 960;      // how far up-sun the horizon looks
constexpr float kNoGround = -1000.0f;
constexpr uint32_t kAbsentRev = 0xFFFFFFFFu;
// Sweep budget per frame: columns rev-checked, and the few allowed full
// recomputes (a recompute is ~50k block reads; the checks are 32 hash hits).
constexpr int32_t kSweepColumnsPerFrame = 160;
constexpr int32_t kRecomputesPerFrame = 20;
// Recenter when the camera comes this close to the coverage edge, in blocks.
constexpr int32_t kEdgeMargin = 256;
constexpr int32_t kOriginSnap = 128;
// Horizon retrigger thresholds: azimuth radians, tan(elevation) absolute.
constexpr float kAzimuthEpsilon = 0.05f;
constexpr float kElevEpsilon = 0.02f;
constexpr float kPi = 3.14159265358979323846f;

[[nodiscard]] bool opaque_block(VoxelEngine::BlockID id) {
    static const std::array<bool, VoxelEngine::BlockRegistry::MAX_BLOCK_TYPES> table = [] {
        std::array<bool, VoxelEngine::BlockRegistry::MAX_BLOCK_TYPES> t{};
        const auto& registry = VoxelEngine::BlockRegistry::get_instance();
        for (uint32_t i = 0; i < VoxelEngine::BlockRegistry::MAX_BLOCK_TYPES; ++i) {
            t[i] = VoxelEngine::HasProperty(
                registry.get_block_fast(static_cast<VoxelEngine::BlockID>(i)).properties,
                VoxelEngine::BlockProperty::Opaque);
        }
        return t;
    }();
    return id < VoxelEngine::BlockRegistry::MAX_BLOCK_TYPES &&
           table[static_cast<uint32_t>(id)];
}

} // namespace

bool Heightfield::create(Context& context, std::string& why) {
    context_ = &context;
    const VkDevice device = context.device();

    const auto make_image = [&](VkFormat format, uint32_t texels, VkImage& image,
                                VmaAllocation& allocation, VkImageView& view) {
        VkImageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {texels, texels, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VmaAllocationCreateInfo alloc_info{};
        alloc_info.usage = VMA_MEMORY_USAGE_AUTO;
        if (vmaCreateImage(device == VK_NULL_HANDLE ? context.allocator() : context.allocator(),
                           &info, &alloc_info, &image, &allocation, nullptr) != VK_SUCCESS) {
            return false;
        }
        VkImageViewCreateInfo view_info{};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = image;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = format;
        view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        return vkCreateImageView(device, &view_info, nullptr, &view) == VK_SUCCESS;
    };
    if (!make_image(VK_FORMAT_R32_SFLOAT, kHeightTexels, height_image_, height_allocation_,
                    height_view_) ||
        !make_image(VK_FORMAT_R32_SFLOAT, kHorizonTexels, horizon_image_,
                    horizon_allocation_, horizon_view_)) {
        why = "vmaCreateImage (heightfield)";
        return false;
    }

    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = kStagingBytes;
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VmaAllocationCreateInfo alloc_info{};
        alloc_info.usage = VMA_MEMORY_USAGE_AUTO;
        alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                           VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo alloc_result{};
        if (vmaCreateBuffer(context.allocator(), &buffer, &alloc_info, &staging_buffer_[slot],
                            &staging_allocation_[slot], &alloc_result) != VK_SUCCESS) {
            why = "vmaCreateBuffer (heightfield staging)";
            return false;
        }
        staging_mapped_[slot] = alloc_result.pMappedData;
    }

    height_mirror_.assign(kHeightTexels * kHeightTexels, kNoGround);
    horizon_mirror_.assign(kHorizonTexels * kHorizonTexels, kNoGround);
    return true;
}

void Heightfield::destroy() {
    if (context_ == nullptr) return;
    const VkDevice device = context_->device();
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (staging_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), staging_buffer_[slot],
                             staging_allocation_[slot]);
            staging_buffer_[slot] = VK_NULL_HANDLE;
        }
    }
    const auto drop_image = [&](VkImage& image, VmaAllocation& allocation,
                                VkImageView& view) {
        if (view != VK_NULL_HANDLE) vkDestroyImageView(device, view, nullptr);
        if (image != VK_NULL_HANDLE) {
            vmaDestroyImage(context_->allocator(), image, allocation);
        }
        view = VK_NULL_HANDLE;
        image = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
    };
    drop_image(height_image_, height_allocation_, height_view_);
    drop_image(horizon_image_, horizon_allocation_, horizon_view_);
    context_ = nullptr;
}

void Heightfield::update(const VoxelEngine::ChunkMap* world, float cam_x, float cam_y,
                         float cam_z, const float sun_dir[3], VkCommandBuffer cmd) {
    (void)cam_y;
    if (context_ == nullptr || !ready()) return;

    if (!coverage_valid_ || cam_x < origin_x_ + kEdgeMargin ||
        cam_x > origin_x_ + kCoverage - kEdgeMargin ||
        cam_z < origin_z_ + kEdgeMargin || cam_z > origin_z_ + kCoverage - kEdgeMargin) {
        recenter(cam_x, cam_z);
    }

    // The horizon depends on where the sun is; a moved sun or moved terrain
    // re-arms the sliced rebuild.
    const float horiz_len = std::sqrt(sun_dir[0] * sun_dir[0] + sun_dir[2] * sun_dir[2]);
    if (horiz_len > 1.0e-4f) {
        const float az = std::atan2(sun_dir[2], sun_dir[0]);
        const float tan_e = sun_dir[1] / horiz_len;
        float da = az - horizon_azimuth_;
        while (da > kPi) da -= 2.0f * kPi;
        while (da < -kPi) da += 2.0f * kPi;
        if (std::fabs(da) > kAzimuthEpsilon ||
            std::fabs(tan_e - horizon_elev_tan_) > kElevEpsilon) {
            horizon_pending_ = true;
        }
    }

    if (world != nullptr) {
        sweep_columns(*world);
    }
    if (height_dirty_) {
        upload_height(cmd);
        height_dirty_ = false;
        height_uploaded_once_ = true;
    }

    if (horizon_pending_ && horizon_row_ < 0) {
        // Snapshot the sun this rebuild marches toward; a sun that keeps
        // moving re-arms the next one on completion.
        horizon_dir_x_ = horiz_len > 1.0e-4f ? sun_dir[0] / horiz_len : 1.0f;
        horizon_dir_z_ = horiz_len > 1.0e-4f ? sun_dir[2] / horiz_len : 0.0f;
        horizon_tan_elev_ = horiz_len > 1.0e-4f ? sun_dir[1] / horiz_len : 1.0f;
        horizon_height_rev_ = height_change_count_;
        horizon_row_ = 0;
    }
    if (horizon_row_ >= 0) {
        const int32_t rows =
            std::min(horizon_rows_per_frame_, Heightfield::kHorizonTexels - horizon_row_);
        const int32_t row0 = horizon_row_;
        horizon_row_ += rows;
        for (int32_t r = row0; r < row0 + rows; ++r) horizon_row(r);
        upload_horizon_rows(cmd, row0, row0 + rows);
        if (horizon_row_ >= Heightfield::kHorizonTexels) {
            horizon_row_ = -1;
            horizon_azimuth_ = std::atan2(horizon_dir_z_, horizon_dir_x_);
            horizon_elev_tan_ = horizon_tan_elev_;
            // Terrain that moved while the rows were being written re-arms the
            // next rebuild; the azimuth/elevation check above does the same
            // for a sun that kept travelling.
            horizon_pending_ = height_change_count_ != horizon_height_rev_;
        }
    }
}

void Heightfield::recenter(float cam_x, float cam_z) {
    // The camera lands near the middle of the new square; the 128-block snap
    // keeps chunk-column boundaries aligned with the texel grid.
    origin_x_ = static_cast<int32_t>(std::floor((cam_x - kCoverage * 0.5f) / kOriginSnap)) *
                kOriginSnap;
    origin_z_ = static_cast<int32_t>(std::floor((cam_z - kCoverage * 0.5f) / kOriginSnap)) *
                kOriginSnap;
    coverage_valid_ = true;

    const int32_t ccx = static_cast<int32_t>(std::floor(cam_x / VoxelEngine::CHUNK_WIDTH));
    const int32_t ccz = static_cast<int32_t>(std::floor(cam_z / VoxelEngine::CHUNK_WIDTH));
    column_order_.clear();
    column_order_.reserve(kCoverage / VoxelEngine::CHUNK_WIDTH *
                          (kCoverage / VoxelEngine::CHUNK_WIDTH));
    const int32_t cx0 = origin_x_ / VoxelEngine::CHUNK_WIDTH;
    const int32_t cz0 = origin_z_ / VoxelEngine::CHUNK_WIDTH;
    const int32_t across = kCoverage / VoxelEngine::CHUNK_WIDTH;
    for (int32_t dz = 0; dz < across; ++dz) {
        for (int32_t dx = 0; dx < across; ++dx) {
            column_order_.emplace_back(cx0 + dx, cz0 + dz);
        }
    }
    std::sort(column_order_.begin(), column_order_.end(), [&](const auto& a, const auto& b) {
        const double da = static_cast<double>(a.first - ccx) * (a.first - ccx) +
                          static_cast<double>(a.second - ccz) * (a.second - ccz);
        const double db = static_cast<double>(b.first - ccx) * (b.first - ccx) +
                          static_cast<double>(b.second - ccz) * (b.second - ccz);
        return da < db;
    });
    sweep_cursor_ = 0;

    // Drop cache entries the new square no longer reaches, then repaint the
    // mirror: cached columns write their texels, the rest read as lit until
    // the sweep reaches them.
    const int32_t keep_x = origin_x_ / VoxelEngine::CHUNK_WIDTH - 2;
    const int32_t keep_z = origin_z_ / VoxelEngine::CHUNK_WIDTH - 2;
    const int32_t keep_x1 = (origin_x_ + kCoverage) / VoxelEngine::CHUNK_WIDTH + 2;
    const int32_t keep_z1 = (origin_z_ + kCoverage) / VoxelEngine::CHUNK_WIDTH + 2;
    for (auto it = tops_cache_.begin(); it != tops_cache_.end();) {
        // tops_cache_ keys are column_key's (cx << 32) | cz, not chunk keys.
        const int32_t cx = static_cast<int32_t>(it->first >> 32);
        const int32_t cz = static_cast<int32_t>(static_cast<uint32_t>(it->first));
        if (cx < keep_x || cx > keep_x1 || cz < keep_z || cz > keep_z1) {
            it = tops_cache_.erase(it);
        } else {
            ++it;
        }
    }
    std::fill(height_mirror_.begin(), height_mirror_.end(), kNoGround);
    for (const auto& [cx, cz] : column_order_) {
        const auto it = tops_cache_.find(Heightfield::column_key(cx, cz));
        if (it != tops_cache_.end() && it->second.valid) write_height_texels(cx, cz);
    }
    height_dirty_ = true;
    horizon_pending_ = true;
    horizon_row_ = -1;
}

void Heightfield::sweep_columns(const VoxelEngine::ChunkMap& world) {
    if (column_order_.empty()) return;
    int32_t budget = kSweepColumnsPerFrame;
    int32_t recomputes = kRecomputesPerFrame;
    while (budget-- > 0 && !column_order_.empty()) {
        if (sweep_cursor_ >= column_order_.size()) sweep_cursor_ = 0;
        const auto [cx, cz] = column_order_[sweep_cursor_++];
        const uint64_t key = column_key(cx, cz);

        auto lock = world.lock_column(cx, cz);
        ColumnTops& tops = tops_cache_[key];
        bool fresh = tops.valid;
        if (fresh) {
            for (int32_t cy = 0; cy < kCyCount; ++cy) {
                const VoxelEngine::ChunkData* cd = world.get_chunk_data_fast(cx, cy, cz);
                const uint32_t rev = cd != nullptr ? cd->edit_revision() : kAbsentRev;
                if (rev != tops.revs[cy]) {
                    fresh = false;
                    break;
                }
            }
        }
        if (fresh) continue;
        if (recomputes-- <= 0) {
            // Out of recompute budget: leave the cursor here so the column is
            // first in line next frame, and stop the sweep for this frame.
            --sweep_cursor_;
            break;
        }
        compute_column_tops(world, cx, cz, tops);
        tops.valid = true;
        write_height_texels(cx, cz);
        ++height_change_count_;
        height_dirty_ = true;
        horizon_pending_ = true;
    }
}

void Heightfield::compute_column_tops(const VoxelEngine::ChunkMap& world, int32_t cx,
                                      int32_t cz, ColumnTops& out) {
    // Caller holds the column's shard lock.
    out.tops.fill(0xFFFF);
    int32_t unresolved = VoxelEngine::CHUNK_WIDTH * VoxelEngine::CHUNK_DEPTH;
    for (int32_t cy = kCyCount - 1; cy >= 0; --cy) {
        const VoxelEngine::ChunkData* cd = world.get_chunk_data_fast(cx, cy, cz);
        // Every cy's revision is recorded even after the tops resolve: the
        // sweep compares all of them, and a 0 here would read as a change
        // every frame.
        out.revs[cy] = cd != nullptr ? cd->edit_revision() : kAbsentRev;
        if (unresolved == 0 || cd == nullptr || cd->is_all_air()) continue;
        for (int32_t lz = 0; lz < VoxelEngine::CHUNK_DEPTH && unresolved > 0; ++lz) {
            for (int32_t lx = 0; lx < VoxelEngine::CHUNK_WIDTH; ++lx) {
                const int32_t idx = lz * VoxelEngine::CHUNK_WIDTH + lx;
                if (out.tops[idx] != 0xFFFF) continue;
                for (int32_t y = VoxelEngine::CHUNK_HEIGHT - 1; y >= 0; --y) {
                    const VoxelEngine::BlockID id = cd->get_block_unsafe(lx, y, lz);
                    if (opaque_block(id)) {
                        out.tops[idx] = static_cast<uint16_t>(cy * VoxelEngine::CHUNK_HEIGHT + y + 1);
                        --unresolved;
                        break;
                    }
                }
            }
        }
    }
}

void Heightfield::write_height_texels(int32_t cx, int32_t cz) {
    // The chunk-column's 32x32 blocks are kTexelsPerChunk^2 heightmap texels,
    // each the max top over its 4x4 block-columns -- all inside this chunk.
    const auto it = tops_cache_.find(column_key(cx, cz));
    if (it == tops_cache_.end() || !it->second.valid) return;
    const ColumnTops& tops = it->second;
    const int32_t tx0 = (cx * VoxelEngine::CHUNK_WIDTH - origin_x_) / kHeightBlocks;
    const int32_t tz0 = (cz * VoxelEngine::CHUNK_DEPTH - origin_z_) / kHeightBlocks;
    for (int32_t tz = 0; tz < kTexelsPerChunk; ++tz) {
        for (int32_t tx = 0; tx < kTexelsPerChunk; ++tx) {
            float best = kNoGround;
            for (int32_t bz = 0; bz < kHeightBlocks; ++bz) {
                for (int32_t bx = 0; bx < kHeightBlocks; ++bx) {
                    const int32_t lx = tx * kHeightBlocks + bx;
                    const int32_t lz = tz * kHeightBlocks + bz;
                    const uint16_t t = tops.tops[lz * VoxelEngine::CHUNK_WIDTH + lx];
                    if (t != 0xFFFF && static_cast<float>(t) > best) best = static_cast<float>(t);
                }
            }
            const int32_t px = tx0 + tx;
            const int32_t pz = tz0 + tz;
            if (px >= 0 && px < kHeightTexels && pz >= 0 && pz < kHeightTexels) {
                height_mirror_[pz * kHeightTexels + px] = best;
            }
        }
    }
}

float Heightfield::height_at(float wx, float wz) const {
    const int32_t tx = static_cast<int32_t>(std::floor((wx - origin_x_) / kHeightBlocks));
    const int32_t tz = static_cast<int32_t>(std::floor((wz - origin_z_) / kHeightBlocks));
    if (tx < 0 || tx >= kHeightTexels || tz < 0 || tz >= kHeightTexels) return kNoGround;
    return height_mirror_[tz * kHeightTexels + tx];
}

void Heightfield::horizon_row(int32_t tz) {
    const float cell = static_cast<float>(kHorizonBlocks);
    for (int32_t tx = 0; tx < kHorizonTexels; ++tx) {
        const float wx = origin_x_ + (static_cast<float>(tx) + 0.5f) * cell;
        const float wz = origin_z_ + (static_cast<float>(tz) + 0.5f) * cell;
        float shadow = kNoGround;
        for (int32_t d = kHorizonStep; d <= kHorizonDist; d += kHorizonStep) {
            const float sx = wx + horizon_dir_x_ * static_cast<float>(d);
            const float sz = wz + horizon_dir_z_ * static_cast<float>(d);
            const float hs = height_at(sx, sz);
            if (hs <= kNoGround * 0.5f) continue;
            const float candidate = hs - static_cast<float>(d) * horizon_tan_elev_;
            if (candidate > shadow) shadow = candidate;
        }
        // The column's own top is the d=0 term: it keeps points inside terrain
        // shadowed even when nothing up-sun rises above them.
        const float own = height_at(wx, wz);
        if (own > shadow) shadow = own;
        horizon_mirror_[tz * kHorizonTexels + tx] = shadow;
    }
}

void Heightfield::upload_height(VkCommandBuffer cmd) {
    const uint32_t slot = context_->frame_slot();
    float* staging = static_cast<float*>(staging_mapped_[slot]);
    std::memcpy(staging, height_mirror_.data(), kHeightBytes);
    vmaFlushAllocation(context_->allocator(), staging_allocation_[slot], 0, kHeightBytes);

    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = height_layout_;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = height_image_;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);

    VkBufferImageCopy copy{};
    copy.bufferOffset = 0;
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {kHeightTexels, kHeightTexels, 1};
    vkCmdCopyBufferToImage(cmd, staging_buffer_[slot], height_image_,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
    height_layout_ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

void Heightfield::upload_horizon_rows(VkCommandBuffer cmd, int32_t row0, int32_t row1) {
    const uint32_t slot = context_->frame_slot();
    const VkDeviceSize row_bytes = kHorizonTexels * sizeof(float);
    float* staging = static_cast<float*>(staging_mapped_[slot]);
    float* dst = staging + kHeightBytes / sizeof(float) + row0 * kHorizonTexels;
    std::memcpy(dst, horizon_mirror_.data() + row0 * kHorizonTexels,
                static_cast<size_t>(row1 - row0) * row_bytes);
    vmaFlushAllocation(context_->allocator(), staging_allocation_[slot],
                       kHeightBytes + static_cast<VkDeviceSize>(row0) * row_bytes,
                       static_cast<VkDeviceSize>(row1 - row0) * row_bytes);

    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = horizon_layout_;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = horizon_image_;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;
    barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);

    VkBufferImageCopy copy{};
    copy.bufferOffset = kHeightBytes + static_cast<VkDeviceSize>(row0) * row_bytes;
    copy.bufferRowLength = kHorizonTexels;
    copy.bufferImageHeight = row1 - row0;
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageOffset = {0, row0, 0};
    copy.imageExtent = {kHorizonTexels, static_cast<uint32_t>(row1 - row0), 1};
    vkCmdCopyBufferToImage(cmd, staging_buffer_[slot], horizon_image_,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
    horizon_layout_ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

} // namespace detail
} // namespace vk1
