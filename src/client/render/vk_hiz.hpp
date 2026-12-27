#ifndef FARLANDS_VK_HIZ_HPP
#define FARLANDS_VK_HIZ_HPP

// -----------------------------------------------------------------------------
// Hi-Z occlusion culling for the chunk draw path.
//
// The frame's own depth becomes a max-reduced mip pyramid (hiz_depth/hiz_mip
// compute passes, recorded after the scene pass closes), a third pass tests
// every drawable's world AABB against it (hiz_test), and the verdicts land in
// a host-visible buffer the draw walk reads on a LATER frame -- one or two
// frames stale, which is why the test fails open everywhere it can: no bounds,
// behind the camera, inside the near exempt radius, or off screen all answer
// "visible". A wrong verdict can only ever keep a draw; the cost of a stale
// one is a popped chunk for a frame, never a hole that stays.
//
// Nothing here touches the draw path's shape: the walk still emits the same
// indirect draws, it just skips the surfaces whose drawable the pyramid proved
// invisible. `--nohiz` leaves the whole thing off.
// -----------------------------------------------------------------------------

#include <vulkan/vulkan.h>

#include <atomic>
#include <cstdint>
#include <vector>

#include "vk_mem_alloc.h"

namespace vk1 {

class Context;

namespace detail {

// The pixel size of pyramid level `level` of a `base`-wide image. Vulkan sizes
// a mip chain by ceil-halving (5 -> 3 -> 2 -> 1), which is NOT `base >> level`
// once a level goes odd: the floor shift drops the edge row/column, and a
// dropped texel can hold the farthest depth -- the one value that keeps a box
// visible. ((base - 1) >> level) + 1 is ceil(base / 2^level) for base >= 1.
[[nodiscard]] inline uint32_t hiz_mip_extent(uint32_t base, uint32_t level) {
    return base == 0 ? 0u : ((base - 1u) >> level) + 1u;
}

class HizOcclusion {
public:
    HizOcclusion() = default;
    ~HizOcclusion() { destroy(); }
    HizOcclusion(const HizOcclusion&) = delete;
    HizOcclusion& operator=(const HizOcclusion&) = delete;

    // Pipelines, layouts, sets and the pyramid sampler. The pyramid image and
    // the draw buffers follow the scene extent and the drawable count, so they
    // are (re)built lazily in record/ensure_capacity rather than here.
    // False means the device could not give the passes what they need; the run
    // continues without occlusion culling.
    bool create(Context& context, const char* shader_dir);
    void destroy();
    [[nodiscard]] bool active() const { return active_; }
    void set_enabled(bool on) { enabled_ = on; }
    // enabled AND built: the one check every caller makes.
    [[nodiscard]] bool enabled() const { return enabled_ && active_; }

    // Per flush, before the drawable walk: picks this frame's slot and clears
    // its draw count. The verdicts are NOT cleared -- they are the GPU's last
    // answer, and reading them stale is the design. Entries and verdicts are
    // keyed by the caller's opaque run key (drawable * facings + facing), not
    // by position in the list. The walk runs on pool threads, so add_draw
    // reserves its entry slot with a compare-exchange on the count: entries
    // are order-independent (each carries its own key), and every reserved
    // slot is written before the walk's join, which is also what record()
    // reads the final count after.
    void begin_frame(uint32_t slot);
    // The walk's side: one entry per testable run (world AABB + key), one
    // forced-visible verdict per untestable key. `ensure_capacity` must have
    // run for the key count already. Thread-safe against other walk threads.
    void add_draw(const float bmin[3], const float bmax[3], uint32_t key);
    // The batch form: `bounds` is 6 floats per entry (min xyz, max xyz),
    // `keys` the matching run keys, `count` entries. One reservation covers
    // the whole batch -- the walk pays a single compare-exchange per drawable
    // instead of one per facing bucket. Entries past the capacity are dropped
    // exactly as repeated add_draw calls would drop them.
    void add_draws(const float* bounds, const uint32_t* keys, uint32_t count);
    void note_visible(uint32_t key);
    // Grow both slots' draw/verdict buffers when the drawable table outgrows
    // them. Rare -- the table only grows -- and a hitch here beats a cull that
    // reads past the mapping.
    bool ensure_capacity(Context& context, uint32_t drawables);
    // The consult, on the hot path: one aligned u32 read off a coherent
    // mapping. Only ever called for slots the walk just listed or marked.
    [[nodiscard]] bool occluded(uint32_t key) const;
    // The GPU side, recorded after the scene pass closes: depth barrier,
    // pyramid build, visibility dispatches. `view_projection` is the frame's
    // own, the same matrix the cull planes came from; `eye` is the camera's
    // world position, the ray origin the test's slab checks run from.
    void record(Context& context, VkCommandBuffer cmd, const float view_projection[16],
                const float eye[3]);

    // How many drawables the last record tested, for the frame summary.
    [[nodiscard]] uint32_t frame_draws() const {
        return frame_draws_.load(std::memory_order_relaxed);
    }

private:
    static constexpr uint32_t kSlots = 2;  // Context::kFrameSlots; asserted in the .cpp
    static constexpr uint32_t kInitialCapacity = 16384;

    struct SlotBuffers {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        void* mapped = nullptr;
        uint32_t capacity = 0;
        size_t verdicts_offset = 0;
    };
    // A replaced draw/verdict buffer cannot be destroyed where it is replaced:
    // the slot's previous submission may still be reading it through the bound
    // descriptor set. It waits here until the slot's next begin_frame, which
    // runs after that slot's fence has signalled -- the same guarantee
    // Context::wait_frame documents for scene-target rebuilds.
    struct RetiredBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
    };

    bool create_pipelines(Context& context, const char* shader_dir);
    bool create_sets(Context& context);
    bool sync_pyramid(Context& context, uint32_t width, uint32_t height);
    void destroy_pyramid();
    bool rebuild_slot_buffers(Context& context, uint32_t slot, uint32_t capacity);
    void write_slot_descriptors(uint32_t slot);
    // Every pyramid level's sampler/storage/depth bindings plus each test
    // set's sampler. Written when the pyramid is (re)built and again only if
    // the scene depth view changes -- rewriting a set a pending command
    // buffer still references is a spec violation, so the steady state writes
    // nothing.
    void write_pyramid_sets(VkImageView depth_view);

    bool active_ = false;
    bool enabled_ = true;
    VkDevice device_ = VK_NULL_HANDLE;
    VmaAllocator allocator_ = VK_NULL_HANDLE;  // pyramid + slot buffers outlive Context& args
    VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
    VkPipeline resolve_pipeline_ = VK_NULL_HANDLE;
    VkPipeline resolve_msaa_pipeline_ = VK_NULL_HANDLE;
    VkPipeline mip_pipeline_ = VK_NULL_HANDLE;
    VkPipeline test_pipeline_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout pyramid_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout test_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    VkSampler pyramid_sampler_ = VK_NULL_HANDLE;
    // One pyramid set per mip level: binding 1 is that level's storage view,
    // written once at sync. A command buffer cannot retarget a bound set
    // between dispatches, so the mip loop binds a different set per level.
    std::vector<VkDescriptorSet> pyramid_sets_;
    VkDescriptorSet test_sets_[kSlots] = {VK_NULL_HANDLE, VK_NULL_HANDLE};

    VkImage pyramid_image_ = VK_NULL_HANDLE;
    VmaAllocation pyramid_allocation_ = VK_NULL_HANDLE;
    VkImageView pyramid_view_ = VK_NULL_HANDLE;  // every mip, for sampling
    std::vector<VkImageView> mip_views_;          // one per level, for storage
    uint32_t pyramid_w_ = 0;
    uint32_t pyramid_h_ = 0;
    uint32_t pyramid_mips_ = 0;
    bool pyramid_general_ = false;
    VkImageView written_depth_view_ = VK_NULL_HANDLE;  // last view the sets name

    SlotBuffers slots_[kSlots];
    std::vector<RetiredBuffer> retired_[kSlots];
    // The slot's test-set bindings name its CURRENT buffer; a rebuild marks
    // this and the write happens where destruction does -- begin_frame for a
    // slot not being recorded, record() for the one that is.
    bool descriptors_pending_[kSlots] = {};
    uint32_t current_slot_ = 0;
    // Atomic: the parallel walk's add_draw reserves entries with compare-
    // exchange. Never exceeds the slot capacity -- the CAS only succeeds
    // while the count is under it -- so record()'s dispatch count stays in
    // bounds without a clamp.
    std::atomic<uint32_t> frame_draws_{0};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HIZ_HPP
