// The staging half of the upload path: `add_surface` turns a SurfaceView into a
// staged Surface (slab range + packed bytes + pending copy), and `stage_surface`
// is where the facing-bucket histogram and index reorder run. Split from
// vk_render_device_upload.cpp, which keeps the batch flush that moves the bytes.

#include "src/client/render/vk_render_device.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {
namespace {

// Which of V1's two pipelines a surface's layout belongs to, or none. The vertex
// input state of each pipeline is frozen to its own layout, so a surface is checked
// against the one it claims. Checking it here rather than at draw time means an
// unsupported surface is refused once, with a count the driver can print, instead
// of being recorded into a frame and rendering garbage.
//
// There are two because V1 draws two things: the chunk surface (24 bytes, four
// streams, indexed) and the far field's (44 bytes, four streams, deindexed triangle
// soup). Both are declared in render/render_device.hpp, so nothing here is a second
// source of truth for either.
enum class SurfaceLayout : std::uint8_t { kChunk, kLod, kNone };

// One layout's own table, checked against every stream of a view. Both layouts are
// FOUR streams, so the stream count cannot tell them apart -- the strides, formats
// and usages can, and each table is checked in full rather than by its first entry.
bool matches_layout(const render::SurfaceView& view, uint32_t count, const uint32_t* strides,
                    const render::AttributeFormat* formats,
                    const render::AttributeUsage* usages) {
    if (view.streams == nullptr || view.stream_count != count) {
        return false;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const render::VertexStream& stream = view.streams[i];
        if (stream.data == nullptr || stream.count == 0) {
            return false;
        }
        if (stream.count != view.streams[0].count) {
            return false;  // the streams are one vertex each, in parallel arrays
        }
        if (stream.stride != strides[i] || stream.format != formats[i]
            || stream.usage != usages[i]) {
            return false;
        }
    }
    return view.index_bytes == nullptr || view.index_count != 0;
}

SurfaceLayout surface_layout(const render::SurfaceView& view) {
    if (matches_layout(view, render::kChunkStreamCount, render::kChunkStreamStrides,
                       render::kChunkStreamFormats, render::kChunkStreamUsages)) {
        return SurfaceLayout::kChunk;
    }
    if (matches_layout(view, render::kLodStreamCount, render::kLodStreamStrides,
                       render::kLodStreamFormats, render::kLodStreamUsages)) {
        return SurfaceLayout::kLod;
    }
    return SurfaceLayout::kNone;
}

uint64_t align_to(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

// The facing experiment's bucket count, mirroring the device's private
// kFacingBuckets (a member cannot be named from here; stage_surface asserts).
constexpr uint32_t kFacingBucketCount = 7;
constexpr uint32_t kFacingBucketOther = 6;

// Classifies one triangle's dominant outward cardinal direction. The engine's
// winding makes e1 x e2 point INTO the surface (the chunk pipeline culls
// CLOCKWISE fronts), so the outward normal is e2 x e1. A triangle whose normal
// is degenerate or not axis-dominant lands in "other", which is never culled.
uint32_t facing_bucket(const float* p0, const float* p1, const float* p2) {
    const float e1x = p1[0] - p0[0], e1y = p1[1] - p0[1], e1z = p1[2] - p0[2];
    const float e2x = p2[0] - p0[0], e2y = p2[1] - p0[1], e2z = p2[2] - p0[2];
    // cross(e2, e1): the negation of the winding's geometric normal.
    const float nx = e2y * e1z - e2z * e1y;
    const float ny = e2z * e1x - e2x * e1z;
    const float nz = e2x * e1y - e2y * e1x;
    const float ax = std::fabs(nx), ay = std::fabs(ny), az = std::fabs(nz);
    const float mags[3] = {ax, ay, az};
    uint32_t axis = 0;
    if (mags[1] > mags[axis]) axis = 1;
    if (mags[2] > mags[axis]) axis = 2;
    const float dominant = mags[axis];
    const float second = std::max(mags[(axis + 1) % 3], mags[(axis + 2) % 3]);
    // Not axis-dominant (a diagonal cross-quad, say) or degenerate: always drawn.
    if (dominant < 1e-4f || second > dominant * 0.5f) {
        return kFacingBucketOther;
    }
    const float n = axis == 0 ? nx : (axis == 1 ? ny : nz);
    const uint32_t plus = n > 0.0f ? 0u : 1u;
    return axis * 2u + plus;
}

// Counts an indexed surface's triangles into `tris`, records each triangle's
// bucket for the index reorder, and -- when `bounds` is given -- grows each
// bucket's AABB over the triangle's three vertices (min xyz, max xyz). The
// bounds are the Hi-Z per-run boxes, in the same mesh space the vertex
// positions already are. Non-indexed surfaces (the far field's triangle soup)
// keep zeroed buckets and bounds: they never take the indirect path the split
// lives on.
void facing_histogram(const render::SurfaceView& view, uint32_t* tris,
                      std::vector<uint8_t>* tri_bucket, float bounds[7][6]) {
    if (view.index_bytes == nullptr || view.index_count == 0
        || view.index_count % 3 != 0) {
        return;
    }
    const render::VertexStream* positions = nullptr;
    for (uint32_t i = 0; i < view.stream_count; ++i) {
        if (view.streams[i].usage == render::AttributeUsage::kPosition) {
            positions = &view.streams[i];
            break;
        }
    }
    if (positions == nullptr || positions->data == nullptr || positions->stride < 12) {
        return;
    }
    const auto vertex = [positions](uint32_t index) -> const float* {
        return reinterpret_cast<const float*>(
            static_cast<const uint8_t*>(positions->data)
            + static_cast<size_t>(index) * positions->stride);
    };
    const uint32_t tri_count = view.index_count / 3;
    if (tri_bucket != nullptr) {
        tri_bucket->resize(tri_count);
    }
    if (bounds != nullptr) {
        for (uint32_t b = 0; b < kFacingBucketCount; ++b) {
            bounds[b][0] = bounds[b][1] = bounds[b][2] = 1.0e30f;
            bounds[b][3] = bounds[b][4] = bounds[b][5] = -1.0e30f;
        }
    }
    const bool wide = view.index_format == render::IndexFormat::kUint32;
    for (uint32_t t = 0; t < tri_count; ++t) {
        uint32_t indices[3];
        for (uint32_t k = 0; k < 3; ++k) {
            const size_t at = static_cast<size_t>(t) * 3u + static_cast<size_t>(k);
            indices[k] = wide ? static_cast<const uint32_t*>(view.index_bytes)[at]
                              : static_cast<const uint16_t*>(view.index_bytes)[at];
        }
        const float* p[3] = {vertex(indices[0]), vertex(indices[1]),
                             vertex(indices[2])};
        const uint32_t bucket = facing_bucket(p[0], p[1], p[2]);
        ++tris[bucket];
        if (tri_bucket != nullptr) {
            (*tri_bucket)[t] = static_cast<uint8_t>(bucket);
        }
        if (bounds != nullptr) {
            for (uint32_t k = 0; k < 3; ++k) {
                for (uint32_t axis = 0; axis < 3; ++axis) {
                    bounds[bucket][axis] =
                        std::min(bounds[bucket][axis], p[k][axis]);
                    bounds[bucket][3 + axis] =
                        std::max(bounds[bucket][3 + axis], p[k][axis]);
                }
            }
        }
    }
}

} // namespace

VulkanRenderDevice::Surface VulkanRenderDevice::stage_surface(
    const render::SurfaceView& view, float bucket_bounds[7][6]) {
    Surface surface;
    if (surface_layout(view) == SurfaceLayout::kNone) {
        return surface;  // no buffer, and the caller counts it as refused
    }
    const uint32_t vertex_count = view.streams[0].count;
    // Both layouts are four streams, which is why one array size serves them; the
    // strides come from the view, so the packing below is layout-agnostic.
    const uint32_t stream_count = view.stream_count;

    uint64_t offsets[render::kChunkStreamCount] = {0, 0, 0, 0};
    uint64_t total = 0;
    for (uint32_t i = 0; i < stream_count; ++i) {
        offsets[i] = align_to(total, 16);
        total = offsets[i] + static_cast<uint64_t>(view.streams[i].count)
                              * static_cast<uint64_t>(view.streams[i].stride);
    }
    const uint64_t index_offset = align_to(total, 16);
    const bool indexed = view.index_bytes != nullptr && view.index_count != 0;
    const uint64_t index_size = indexed
        ? static_cast<uint64_t>(view.index_count)
              * (view.index_format == render::IndexFormat::kUint16 ? 2u : 4u)
        : 0;
    total = index_offset + index_size;
    if (total == 0) {
        return surface;
    }

    // The facing experiment: bucket the surface's triangles by cardinal facing
    // and rewrite the index buffer so each bucket is one contiguous range --
    // the draw split then emits a run per visible bucket with no per-draw sort.
    // Non-indexed surfaces keep zeroed buckets and upload unchanged. The whole
    // pass is behind the flag: with `--face-cull` off an upload is byte-for-byte
    // what it was before the experiment existed.
    static_assert(kFacingBucketCount == kFacingBuckets,
                  "the device's facing buckets and this file's must match");
    uint32_t facing_tris[kFacingBucketCount] = {};
    std::vector<uint8_t> tri_bucket;
    if (facing_cull_enabled_) {
        facing_histogram(view, facing_tris, &tri_bucket, bucket_bounds);
    }
    const void* index_source = view.index_bytes;
    std::vector<uint8_t> reordered_indices;
    if (!tri_bucket.empty()) {
        // Counting sort, stable: bucket offsets in triangle units, then each
        // triangle's three indices land in bucket order.
        uint32_t bucket_offsets[kFacingBucketCount] = {};
        uint32_t running = 0;
        for (uint32_t b = 0; b < kFacingBucketCount; ++b) {
            bucket_offsets[b] = running;
            running += facing_tris[b];
        }
        reordered_indices.resize(static_cast<size_t>(index_size));
        const bool wide = view.index_format == render::IndexFormat::kUint32;
        const uint32_t element_size = wide ? 4u : 2u;
        for (size_t t = 0; t < tri_bucket.size(); ++t) {
            const uint32_t out_tri = bucket_offsets[tri_bucket[t]]++;
            for (uint32_t k = 0; k < 3; ++k) {
                const size_t at = t * 3 + k;
                uint32_t index = wide
                    ? static_cast<const uint32_t*>(view.index_bytes)[at]
                    : static_cast<const uint16_t*>(view.index_bytes)[at];
                uint8_t* out = reordered_indices.data()
                               + (static_cast<size_t>(out_tri) * 3 + k) * element_size;
                if (wide) {
                    std::memcpy(out, &index, 4);
                } else {
                    const uint16_t narrow = static_cast<uint16_t>(index);
                    std::memcpy(out, &narrow, 2);
                }
            }
        }
        index_source = reordered_indices.data();
    }

    uint32_t slab = UINT32_MAX;
    VkDeviceSize range_offset = 0;
    if (!allocate_range(total, slab, range_offset)) {
        return surface;
    }

    // Written straight into the mapped block, at a 4-byte boundary, which is what
    // vkCmdCopyBuffer wants of a srcOffset; the 16-byte alignment inside the surface is for
    // the destination and is unchanged.
    VkDeviceSize staging_offset = 0;
    VkBuffer staging_buffer = VK_NULL_HANDLE;
    uint8_t* base = nullptr;
    if (!staging_write(total, staging_offset, staging_buffer, base)) {
        free_range(slab, range_offset, total);
        return Surface{};
    }
    for (uint32_t i = 0; i < stream_count; ++i) {
        const render::VertexStream& stream = view.streams[i];
        std::memcpy(base + offsets[i], stream.data,
                    static_cast<size_t>(stream.count) * stream.stride);
    }
    if (indexed) {
        std::memcpy(base + index_offset, index_source, static_cast<size_t>(index_size));
    }
    PendingCopy copy;
    copy.destination = slabs_[slab].buffer;
    copy.source = staging_buffer;
    copy.dst_offset = range_offset;
    copy.offset = staging_offset;
    copy.size = total;
    pending_copies_.push_back(copy);

    surface.buffer = copy.destination;
    surface.slab = slab;
    surface.range_offset = range_offset;
    surface.range_size = total;
    surface.vertex_count = vertex_count;
    surface.index_count = view.index_count;
    surface.indexed = indexed;
    surface.index_type = view.index_format == render::IndexFormat::kUint16 ? VK_INDEX_TYPE_UINT16
                                                                        : VK_INDEX_TYPE_UINT32;
    // Absolute in the slab: the draw path binds the buffer and these offsets unchanged.
    for (uint32_t i = 0; i < stream_count; ++i) {
        surface.stream_offsets[i] = range_offset + offsets[i];
    }
    surface.index_offset = range_offset + index_offset;
    for (uint32_t b = 0; b < kFacingBucketCount; ++b) {
        surface.facing_tris[b] = facing_tris[b];
    }
    return surface;
}

uint32_t VulkanRenderDevice::add_surface(render::MeshHandle mesh,
                                         const render::SurfaceView& surface) {
    MeshSlot* slot = find_mesh(mesh);
    if (slot == nullptr) {
        return UINT32_MAX;
    }
    float bucket_bounds[kFacingBucketCount][6] = {};
    Surface staged = stage_surface(surface, bucket_bounds);
    if (staged.buffer == VK_NULL_HANDLE) {
        ++skipped_surfaces_;
        std::fprintf(stderr,
                     "vulkan_v1: a surface was refused (layout %u streams); this device draws "
                     "the engine's chunk layout and the far field's\n",
                     surface.stream_count);
        return UINT32_MAX;
    }
    // The mesh's per-bucket table: union each bucket the surface produced, and
    // remember whether any surface stayed unbucketed -- that is the case the
    // whole-mesh Hi-Z verdict answers for.
    bool unbucketed = true;
    for (uint32_t b = 0; b < kFacingBucketCount; ++b) {
        if (staged.facing_tris[b] == 0) {
            continue;
        }
        unbucketed = false;
        const bool first = (slot->bucket_mask & (1u << b)) == 0;
        slot->bucket_mask |= 1u << b;
        for (uint32_t axis = 0; axis < 3; ++axis) {
            slot->bucket_bounds[b][axis] =
                first ? bucket_bounds[b][axis]
                      : std::min(slot->bucket_bounds[b][axis],
                                 bucket_bounds[b][axis]);
            slot->bucket_bounds[b][3 + axis] =
                first ? bucket_bounds[b][3 + axis]
                      : std::max(slot->bucket_bounds[b][3 + axis],
                                 bucket_bounds[b][3 + axis]);
        }
    }
    slot->has_unbucketed = slot->has_unbucketed || unbucketed;
    slot->surfaces.push_back(staged);
    if (water_pipeline_ != nullptr && staged.material == water_material_) {
        ++slot->pass_surfaces[1];
    } else {
        ++slot->pass_surfaces[0];
    }
    cull_hot_dirty_ = true;  // surface set and pass split feed the CullHot records
    return static_cast<uint32_t>(slot->surfaces.size() - 1);
}

} // namespace vk1
