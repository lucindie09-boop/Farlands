// Sky light: the scalar channel's own walk, and the two places it is run from.
//
// Sky light's value came from a per-column scan alone. That scan is exact inside
// a column and says nothing about the cell beside it: a cell under a ceiling came
// out 0 however bright the air one step away was, so a 3x3 roof over open ground
// was a hole rather than a dimple and a cave mouth stopped dead. This file runs
// the same six-neighbour relaxation the block-light engine uses -- a step costs 1
// plus the destination's light_opacity, and an opaque block takes nothing -- over
// the sky channel, so shade becomes a gradient that grows with distance to the
// nearest open column: the ring under a 3x3 roof reads 14 and its centre 13, a
// 4x4 reads 14 on the outer ring and 13 inside, and 0 is reserved for volumes no
// open column can reach.
//
// Two properties keep it affordable, and both are load-bearing:
//
//   1. A walk only ever RAISES a level. A column is a lower bound on the cell it
//      wrote, and relaxation from lower bounds reaches the same fixed point
//      whatever order it runs in -- so a partial pass is safe, a re-run is a
//      no-op, and nothing here ever needs a snapshot to compare against.
//   2. Bright cells are never enumerated on chunk install. The arriving chunk's
//      scan already wrote its open columns, so the pass walks only the cells that
//      can beat a neighbour (its shade) plus its six border planes. A plain, an
//      ocean and a solid chunk walk nothing at all, which is the common case
//      while streaming and the whole reason this is not a second region pass.
//
// Liquid cells are shade too, but they are deliberately NOT walked: an ocean's
// column already dims by its own opacity three levels a block, the sideways
// contribution there is a rounding difference, and walking every water cell of
// every arriving ocean chunk would put the pass on the streaming hot path for a
// result nobody can see. The same exclusion applies to the targets of the
// install pass, noted at each site.
//
// The chunk-install pass itself (scatter_sky_light_region and its locked form)
// lives in light_propagator_sky_install.cpp; the helpers both units share are in
// light_propagator_sky_internal.hpp.

#include "lighting/light_propagator.hpp"
#include "lighting/light_propagator_sky_internal.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
// The public install entry marks the meshes of what it changed, the same way
// propagate_block_light_region does -- through LightRemeshTarget, so this file no
// longer needs the mesh manager to be a complete type. Tests pass their own
// LightRemeshTarget fake to observe the marks.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

namespace VoxelEngine {

namespace {

// See the note on the block-light walk's trim: the buffer is reused between calls
// so the steady case never allocates, but a pathological pass can grow it and the
// memory would then sit pinned in the worker thread forever.
constexpr size_t kQueueBufferTrimCapacity = 4096;

void trim_queue_buffer(std::vector<SkyNode>& buffer) {
    if (buffer.capacity() > kQueueBufferTrimCapacity) {
        std::vector<SkyNode> trimmed;
        trimmed.reserve(64);
        buffer.swap(trimmed);
    }
}

}  // namespace

thread_local std::vector<SkyNode> LightPropagator::sky_add_buffer;
thread_local std::vector<SkyNode> LightPropagator::sky_remove_buffer;

void LightPropagator::sky_propagate_add_locked(std::vector<SkyNode>& queue,
                                               int32_t region_cx, int32_t region_cy, int32_t region_cz,
                                               uint32_t* modified_out) {
    const BlockRegistry& registry = BlockRegistry::get_instance();
    queue.reserve(1024);

    size_t idx = 0;
    while (idx < queue.size()) {
        const SkyNode node = queue[idx++];
        // A level-1 cell has nothing left to give: one step costs at least one
        // level, so everything it touches would land on 0.
        if (node.level <= 1) continue;
        const uint8_t next = static_cast<uint8_t>(node.level - 1);

        for (int i = 0; i < 6; ++i) {
            int32_t ncx = node.cx;
            int32_t ncy = node.cy;
            int32_t ncz = node.cz;
            int16_t nx = static_cast<int16_t>(node.x + kDiamondOffsets[i][0]);
            int16_t ny = static_cast<int16_t>(node.y + kDiamondOffsets[i][1]);
            int16_t nz = static_cast<int16_t>(node.z + kDiamondOffsets[i][2]);

            wrap_local_to_world(nx, ny, nz, ncx, ncy, ncz);

            // The caller holds an exclusive band around ONE chunk. A seed outside
            // the centre chunk is ALWAYS on the band's inner edge along the axis it
            // crossed -- it is the neighbour's cell one step across the boundary, so
            // local 0 or 31 there -- which is what makes refusing an outward step
            // lossless rather than merely safe. Leaving the band from such a seed
            // needs it to cross the neighbour's other 31 cells first: 32 steps,
            // against a budget of 14 (a level is at most 15 and the first step is
            // spent). A seed in the centre chunk is 15 steps from the band's own
            // edge at most. So a step that would land outside is a step onto a shard
            // nobody locked AND a level no chain here can reach.
            const int32_t dcx = ncx - region_cx;
            const int32_t dcy = ncy - region_cy;
            const int32_t dcz = ncz - region_cz;
            if (!sky_in_band(dcx, dcy, dcz)) continue;

            ChunkData* dst = chunk_map->get_chunk_data_fast(ncx, ncy, ncz);
            if (!dst) {
                // Light spilling toward a chunk that is not resident is not tracked
                // here the way block light tracks it. A chunk's own column scan is
                // the source of truth for its cells, and its install pass seeds from
                // this side of the boundary, so the value is recovered by the
                // arriving chunk rather than by a pending-removal set.
                continue;
            }

            const BlockID neighbor_block = dst->get_block_unsafe(nx, ny, nz);
            const BlockType& neighbor_type = registry.get_block(neighbor_block);
            if (HasProperty(neighbor_type.properties, BlockProperty::Opaque)) continue;

            const int extra = neighbor_type.light_opacity;
            const uint8_t acquired = extra > 0
                                         ? static_cast<uint8_t>(std::max(0, static_cast<int>(next) - extra))
                                         : next;
            const uint8_t cur = dst->get_sky_light_unsafe(nx, ny, nz);
            if (acquired > cur) {
                dst->set_sky_light_unsafe(nx, ny, nz, acquired);
                if (modified_out != nullptr) {
                    *modified_out |= sky_slot_bit(dcx, dcy, dcz);
                }
                queue.push_back({ncx, ncy, ncz, nx, ny, nz, acquired});
            }
        }
    }

    trim_queue_buffer(queue);
}

void LightPropagator::sky_propagate_remove_locked(std::vector<SkyNode>& remove_queue,
                                                  std::vector<SkyNode>& add_queue,
                                                  int32_t region_cx, int32_t region_cy, int32_t region_cz) {
    const BlockRegistry& registry = BlockRegistry::get_instance();
    remove_queue.reserve(64);
    add_queue.reserve(64);

    size_t idx = 0;
    while (idx < remove_queue.size()) {
        const SkyNode node = remove_queue[idx++];
        if (node.level <= 1) continue;
        const uint8_t next = static_cast<uint8_t>(node.level - 1);

        for (int i = 0; i < 6; ++i) {
            int32_t ncx = node.cx;
            int32_t ncy = node.cy;
            int32_t ncz = node.cz;
            int16_t nx = static_cast<int16_t>(node.x + kDiamondOffsets[i][0]);
            int16_t ny = static_cast<int16_t>(node.y + kDiamondOffsets[i][1]);
            int16_t nz = static_cast<int16_t>(node.z + kDiamondOffsets[i][2]);

            wrap_local_to_world(nx, ny, nz, ncx, ncy, ncz);

            const int32_t dcx = ncx - region_cx;
            const int32_t dcy = ncy - region_cy;
            const int32_t dcz = ncz - region_cz;
            if (!sky_in_band(dcx, dcy, dcz)) continue;

            ChunkData* dst = chunk_map->get_chunk_data_fast(ncx, ncy, ncz);
            if (!dst) continue;

            const uint8_t cur = dst->get_sky_light_unsafe(nx, ny, nz);
            if (cur == 0) continue;

            const BlockID neighbor_block = dst->get_block_unsafe(nx, ny, nz);
            const BlockType& neighbor_type = registry.get_block(neighbor_block);
            if (HasProperty(neighbor_type.properties, BlockProperty::Opaque)) continue;

            // Was this cell's level something a step from `node` would have made?
            // The chain's prediction uses the DESTINATION's opacity, because that is
            // what a step into this cell costs. A cell at or below the prediction is
            // cleared and carries the walk on; anything brighter came from a source
            // of its own and is kept -- and handed to the add queue, because the
            // volume this walk is about to clear has to be refillable by it.
            const int extra = neighbor_type.light_opacity;
            const uint8_t predicted = extra > 0
                                          ? static_cast<uint8_t>(std::max(0, static_cast<int>(next) - extra))
                                          : next;
            if (cur > predicted) {
                add_queue.push_back({ncx, ncy, ncz, nx, ny, nz, cur});
                continue;
            }

            dst->set_sky_light_unsafe(nx, ny, nz, 0);
            // Carry the cell's old level: it is what tells the next step what this
            // chain could have produced further out. Each cell is cleared at most
            // once (it is zero afterwards and zero is skipped), so a region with
            // many surviving sources still terminates.
            remove_queue.push_back({ncx, ncy, ncz, nx, ny, nz, cur});
        }
    }

    // Only the removal queue is trimmed. `add_queue` is an OUTPUT: the caller runs
    // the add walk over it afterwards, and swapping its storage away would empty
    // the survivors' refill.
    trim_queue_buffer(remove_queue);
}

void LightPropagator::sky_light_recompute_column_locked(int32_t cx, int32_t cy, int32_t cz,
                                                        int32_t x, int32_t z) {
    // One column is the degenerate batch, and the two paths must not drift: a
    // single edit and a paste have to leave the same field behind.
    //
    // The list is reused rather than rebuilt: a block placement lands here, so a
    // fresh one-element vector per edit is a heap allocation the edit path can
    // simply not pay. Reusing it is safe because this is not re-entrant -- nothing
    // it calls recomputes a column.
    static thread_local std::vector<uint32_t> one_column;
    one_column.clear();
    one_column.push_back((static_cast<uint32_t>(x) << 16) | (static_cast<uint32_t>(z) & 0xFFFFu));
    // The caller is the block-edit path, which dirties the whole 3x3x3 afterwards,
    // so the mask is not needed here.
    (void)sky_light_recompute_columns_locked(cx, cy, cz, one_column);
}

uint32_t LightPropagator::sky_light_recompute_columns_locked(int32_t cx, int32_t cy, int32_t cz,
                                                            const std::vector<uint32_t>& columns) {
    ChunkData* chunk = chunk_map->get_chunk_data_fast(cx, cy, cz);
    if (!chunk) return 0;
    ChunkData* above = chunk_map->get_chunk_data_fast(cx, cy + 1, cz);

    // Reused across calls and across the columns of one call, so a paste that
    // re-scans a chunk's worth of columns does not allocate a change list per
    // column. SkyColumnChange is a plain struct, so the buffer is safe to keep
    // (the rule about static engine-typed state is about engine-bound types,
    // not plain data).
    static thread_local std::vector<SkyColumnChange> changes;
    sky_remove_buffer.clear();
    sky_add_buffer.clear();

    for (const uint32_t column : columns) {
        const int32_t x = static_cast<int32_t>(column >> 16);
        const int32_t z = static_cast<int32_t>(column & 0xFFFFu);
        changes.clear();
        chunk->propagate_sky_light_column(x, z, above, &changes);
        for (const SkyColumnChange& change : changes) {
            const int16_t ly = change.y;
            if (change.old_level > change.new_level) {
                // The cell used to pass this much light on and no longer does. It is
                // already carrying its new (lower) value from the scan; the walk's job
                // is to un-propagate what left this column through its sides.
                sky_remove_buffer.push_back({cx, cy, cz, static_cast<int16_t>(x), ly,
                                             static_cast<int16_t>(z), change.old_level});
            } else if (change.new_level > change.old_level) {
                // The column gained light (a block above was broken): relax it out.
                sky_add_buffer.push_back({cx, cy, cz, static_cast<int16_t>(x), ly,
                                          static_cast<int16_t>(z), change.new_level});
            }
        }
    }

    if (sky_remove_buffer.empty() && sky_add_buffer.empty()) return 0;

    uint32_t modified = 0;
    if (!sky_remove_buffer.empty()) {
        sky_propagate_remove_locked(sky_remove_buffer, sky_add_buffer, cx, cy, cz);
    }
    if (!sky_add_buffer.empty()) {
        sky_propagate_add_locked(sky_add_buffer, cx, cy, cz, &modified);
    }
    return modified;
}

void LightPropagator::queue_sky_seam(int32_t cx, int32_t cy, int32_t cz) {
    std::lock_guard<std::mutex> guard(sky_seams_mutex_);
    sky_seams_.insert({cy, cx, cz});
}

void LightPropagator::queue_sky_seams_around(int32_t cx, int32_t cy, int32_t cz) {
    std::lock_guard<std::mutex> guard(sky_seams_mutex_);
    for (int32_t dy = -1; dy <= 1; ++dy)
        for (int32_t dx = -1; dx <= 1; ++dx)
            for (int32_t dz = -1; dz <= 1; ++dz)
                sky_seams_.insert({cy + dy, cx + dx, cz + dz});
}

size_t LightPropagator::pending_sky_seams() const {
    std::lock_guard<std::mutex> guard(sky_seams_mutex_);
    return sky_seams_.size();
}

size_t LightPropagator::drain_sky_seams(size_t max_rescans, size_t max_checks) {
    if (chunk_map == nullptr) return 0;
    const BlockRegistry& registry = BlockRegistry::get_instance();
    std::vector<uint32_t> columns;
    size_t rescans = 0;
    for (size_t check = 0; check < max_checks && rescans < max_rescans; ++check) {
        int32_t cx = 0, cy = 0, cz = 0;
        {
            std::lock_guard<std::mutex> guard(sky_seams_mutex_);
            if (sky_seams_.empty()) break;
            const auto it = std::prev(sky_seams_.end());
            cy = (*it)[0];
            cx = (*it)[1];
            cz = (*it)[2];
            sky_seams_.erase(it);
        }

        columns.clear();
        {
            const uint64_t keys[2] = {chunk_map->get_chunk_key(cx, cy, cz),
                                      chunk_map->get_chunk_key(cx, cy - 1, cz)};
            auto lock = chunk_map->lock_keys(keys, 2);
            const ChunkData* above = chunk_map->get_chunk_data_fast(cx, cy, cz);
            const ChunkData* below = chunk_map->get_chunk_data_fast(cx, cy - 1, cz);
            if (above == nullptr || below == nullptr) continue;
            for (int32_t x = 0; x < CHUNK_WIDTH; ++x) {
                for (int32_t z = 0; z < CHUNK_DEPTH; ++z) {
                    if (above->get_sky_light_unsafe(x, 0, z) == below->sky_seed(x, z)) continue;
                    // An opaque top block scans to zero whatever the seed is.
                    const BlockID top = below->get_block_unsafe(x, CHUNK_HEIGHT - 1, z);
                    if (HasProperty(registry.get_block(top).properties, BlockProperty::Opaque)) continue;
                    columns.push_back((static_cast<uint32_t>(x) << 16) | static_cast<uint32_t>(z));
                }
            }
        }
        if (columns.empty()) continue;

        const int32_t by = cy - 1;
        uint32_t modified = 0;
        {
            uint64_t keys[27];
            int idx = 0;
            for (int dz = -1; dz <= 1; ++dz)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        keys[idx++] = chunk_map->get_chunk_key(cx + dx, by + dy, cz + dz);
            auto lock = chunk_map->lock_keys_exclusive(keys);
            modified = sky_light_recompute_columns_locked(cx, by, cz, columns);
        }
        ++rescans;

        // The rescanned chunk can cast onto the next one down, and its walks can
        // have written any neighbour's bottom row.
        queue_sky_seams_around(cx, by, cz);

        // The returned mask covers only the cells that got brighter. A shadow
        // darkens the rescanned chunk and can reach its faces, so mark those too.
        modified |= sky_slot_bit(0, 0, 0) | sky_slot_bit(-1, 0, 0) | sky_slot_bit(1, 0, 0) |
                    sky_slot_bit(0, -1, 0) | sky_slot_bit(0, 0, -1) | sky_slot_bit(0, 0, 1);
        if (remesh_target != nullptr) {
            for (int32_t dz = -1; dz <= 1; ++dz)
                for (int32_t dy = -1; dy <= 1; ++dy)
                    for (int32_t dx = -1; dx <= 1; ++dx)
                        if ((modified & sky_slot_bit(dx, dy, dz)) != 0)
                            remesh_target->mark_chunk_dirty_for_light(cx + dx, by + dy, cz + dz);
        }
    }
    return rescans;
}

}  // namespace VoxelEngine
