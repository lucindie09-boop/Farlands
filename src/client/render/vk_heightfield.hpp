#ifndef FARLANDS_VK_HEIGHTFIELD_HPP
#define FARLANDS_VK_HEIGHTFIELD_HPP

// -----------------------------------------------------------------------------
// The god-ray heightfield: two small textures the post pass's world-space march
// reads instead of a shadow map.
//
// `height` holds, per 4x4-block cell of a 2048-block square centred on the
// camera, the highest OPAQUE block's top y (R32F; -1000 where no chunk data
// covers the cell, which the shader reads as fully lit). `horizon` holds, per
// 8x8-block cell of the same square, the column's sun-shadow height: the
// maximum over up-sun distances of (terrain top - distance * tan(elevation)),
// which is exactly "the highest y a point at this column can have and still be
// shadowed" for a heightfield. A march sample is sunlit when its y clears both
// the local height and the shadow height.
//
// Both are built on the CPU, frame-sliced: chunk column tops are cached per
// chunk-column and validated by ChunkData::edit_revision, and the horizon is
// recomputed in row bands only when the sun moved or the heightfield changed.
// Nothing here runs when the god rays are off -- `update` is only called for
// a frame that will draw them.
// -----------------------------------------------------------------------------

#include "core/chunk_map.hpp"
#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <vulkan/vulkan.h>

namespace vk1 {

class Context;

namespace detail {

class Heightfield {
public:
    // The world-space square both textures cover, in blocks, and the cell sizes.
    static constexpr int32_t kCoverage = 2048;
    static constexpr int32_t kHeightTexels = 512;   // 4 blocks per texel
    static constexpr int32_t kHorizonTexels = 256;  // 8 blocks per texel
    static constexpr int32_t kCyCount = VoxelEngine::WORLD_HEIGHT_Y / VoxelEngine::CHUNK_HEIGHT;

    bool create(Context& context, std::string& why);
    void destroy();

    // One frame of upkeep, recorded into `cmd` before the post chain runs:
    // sweep a slice of chunk-columns for block changes, upload what moved,
    // and advance the horizon rebuild when one is pending. `world` may be
    // null (a run with no streamed map); the textures then keep their last
    // contents, which the shader reads as lit.
    void update(const VoxelEngine::ChunkMap* world, float cam_x, float cam_y, float cam_z,
                const float sun_dir[3], VkCommandBuffer cmd);

    [[nodiscard]] VkImageView height_view() const { return height_view_; }
    [[nodiscard]] VkImageView horizon_view() const { return horizon_view_; }
    [[nodiscard]] bool ready() const { return height_view_ != VK_NULL_HANDLE; }
    // World-space min corner of the covered square; the shader maps
    // (world_xz - origin) / kCoverage into texture UV.
    [[nodiscard]] int32_t origin_x() const { return origin_x_; }
    [[nodiscard]] int32_t origin_z() const { return origin_z_; }

private:
    // One chunk-column's cached tops: the block revision of every cy chunk and
    // the resolved top y+1 per local column (0xFFFF = no opaque block).
    struct ColumnTops {
        std::array<uint32_t, kCyCount> revs{};
        std::array<uint16_t, VoxelEngine::CHUNK_WIDTH * VoxelEngine::CHUNK_DEPTH> tops{};
        bool valid = false;
    };

    // Packs a chunk-column's (cx, cz) for tops_cache_; cy is not part of it --
    // the cache holds every cy's revision inside the entry.
    [[nodiscard]] static uint64_t column_key(int32_t cx, int32_t cz) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32) |
               static_cast<uint32_t>(cz);
    }

    void recenter(float cam_x, float cam_z);
    void sweep_columns(const VoxelEngine::ChunkMap& world);
    void compute_column_tops(const VoxelEngine::ChunkMap& world, int32_t cx, int32_t cz,
                             ColumnTops& out);
    void write_height_texels(int32_t cx, int32_t cz);
    void upload_height(VkCommandBuffer cmd);
    void upload_horizon_rows(VkCommandBuffer cmd, int32_t row0, int32_t row1);
    void horizon_row(int32_t tz);
    [[nodiscard]] float height_at(float wx, float wz) const;

    Context* context_ = nullptr;

    VkImage height_image_ = VK_NULL_HANDLE;
    VmaAllocation height_allocation_ = VK_NULL_HANDLE;
    VkImageView height_view_ = VK_NULL_HANDLE;
    VkImage horizon_image_ = VK_NULL_HANDLE;
    VmaAllocation horizon_allocation_ = VK_NULL_HANDLE;
    VkImageView horizon_view_ = VK_NULL_HANDLE;
    VkImageLayout height_layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageLayout horizon_layout_ = VK_IMAGE_LAYOUT_UNDEFINED;

    // CPU mirrors of what the textures should hold, and per-slot staging that
    // the frame's command buffer copies from. The horizon half of the staging
    // buffer starts at kHeightBytes.
    static constexpr VkDeviceSize kHeightBytes =
        static_cast<VkDeviceSize>(kHeightTexels) * kHeightTexels * sizeof(float);
    static constexpr VkDeviceSize kStagingBytes = kHeightBytes +
        static_cast<VkDeviceSize>(kHorizonTexels) * kHorizonTexels * sizeof(float);
    std::vector<float> height_mirror_;
    std::vector<float> horizon_mirror_;
    VkBuffer staging_buffer_[Context::kFrameSlots] = {};
    VmaAllocation staging_allocation_[Context::kFrameSlots] = {};
    void* staging_mapped_[Context::kFrameSlots] = {};

    std::unordered_map<uint64_t, ColumnTops> tops_cache_;
    // Coverage chunk-columns in near-to-far order from the camera, rebuilt on
    // recentering; the sweep cursor walks it.
    std::vector<std::pair<int32_t, int32_t>> column_order_;
    size_t sweep_cursor_ = 0;
    int32_t origin_x_ = 0;
    int32_t origin_z_ = 0;
    bool coverage_valid_ = false;
    bool height_dirty_ = false;
    bool height_uploaded_once_ = false;

    // Horizon rebuild state: `horizon_row_` is the next row to compute, -1
    // while idle; `horizon_pending_` says a rebuild is wanted. A rebuild
    // snapshots the sun and the change count at its start and re-arms itself
    // when either moved while it ran.
    bool horizon_pending_ = false;
    int32_t horizon_row_ = -1;
    int32_t horizon_rows_per_frame_ = 8;
    float horizon_dir_x_ = 1.0f;
    float horizon_dir_z_ = 0.0f;
    float horizon_tan_elev_ = 1.0f;
    float horizon_azimuth_ = 0.0f;
    float horizon_elev_tan_ = 1.0f;
    uint32_t horizon_height_rev_ = 0;
    uint32_t height_change_count_ = 0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HEIGHTFIELD_HPP
