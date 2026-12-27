#ifndef FARLANDS_VK_SCENE_STATS_HPP
#define FARLANDS_VK_SCENE_STATS_HPP

// Frame statistics, moved out of `vk_scene.cpp` so that file stays under the 500-line
// cap as the measurement flags grow. The move is verbatim; the one addition is
// `unbounded`, which counts the surfaces drawn without ever being tested.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {

// The per-frame geometry facts a run's stats want beyond the draw counters: the
// drawn triangles' distance histogram (six 256-block buckets, the last the tail)
// and the occlusion probe's totals for the most recently zipped frame -- five
// uint64s: draws, fully occluded draws, triangles, occluded triangles, samples.
// A null pointer means the run did not measure that half.
struct FrameGeometry {
    const uint64_t* dist_tris = nullptr;
    const uint64_t* occ_frame = nullptr;
    // The facing experiment's nine totals: drawn tris per bucket, the mask's
    // culled estimate, and the commands the split emitted. Null = not measured.
    const uint64_t* facing_frame = nullptr;
    // `flush()`'s CPU split for the frame just recorded: the upload drain and the
    // cull+emit record walk. Zero on a device that does not measure them.
    double flush_upload_ms = 0.0;
    double flush_record_ms = 0.0;
    // The cull walk's own wall time inside flush_record_ms, and --walk-profile's
    // per-phase tsc ticks (null when the flag is off). Percentages only.
    double walk_ms = 0.0;
    const uint64_t* walk_prof = nullptr;
    // The frame's dropped draws, two uint64s: surfaces skipped past the slab
    // array, commands dropped past a region's capacity. Null = not measured.
    const uint64_t* integrity_frame = nullptr;
    // Hi-Z occlusion for the frame just recorded: drawables the visibility
    // test covered and surfaces the walk skipped on its verdict. Zero on a
    // run without the pass.
    uint32_t hiz_culled = 0;
    uint32_t hiz_entries = 0;
    // The occlusion probe's breakdown, flat pairs {tris, occluded tris}:
    // `occ_facing` is 8 slots (six cardinals, other, unsplit) x 2, `occ_dist`
    // the 6 distance bands x 2. Null = the probe is not running.
    const uint64_t* occ_facing = nullptr;
    const uint64_t* occ_dist = nullptr;
};

// One render pass's measured GPU time, from two consecutive timestamps. The name is
// "scene", "present", or a post-chain pass ("blur@2", "godrays", ...).
struct GpuPassTime {
    std::string name;
    double ms = 0.0;
};

// A bounded frame-time distribution: fixed buckets instead of one sample per frame, so a
// long run's memory stays the same and one add is a branch and an increment. Fine buckets
// are 1/64 ms up to 32 ms (where the 500-700 fps streaming frames live), quarter-ms to
// 128 ms, and whole ms to 1024 ms; past that an overflow bucket reports the worst seen.
class TimeHistogram {
public:
    void add(double ms) {
        if (ms < 0.0) ms = 0.0;
        if (ms < kFineLimitMs) {
            uint32_t index = static_cast<uint32_t>(ms * kFineScale);
            if (index >= kFineBins) index = kFineBins - 1;
            ++bins_[index];
        } else if (ms < kMidLimitMs) {
            uint32_t index = static_cast<uint32_t>((ms - kFineLimitMs) * kMidScale);
            if (index >= kMidBins) index = kMidBins - 1;
            ++bins_[kFineBins + index];
        } else if (ms < kCoarseLimitMs) {
            uint32_t index = static_cast<uint32_t>(ms - kMidLimitMs);
            if (index >= kCoarseBins) index = kCoarseBins - 1;
            ++bins_[kFineBins + kMidBins + index];
        } else {
            ++bins_[kTotalBins];
            if (ms > overflow_max_) {
                overflow_max_ = ms;
            }
        }
        ++count_;
    }

    [[nodiscard]] double percentile(double q) const {
        if (count_ == 0) {
            return 0.0;
        }
        // Nearest-rank: the sample at rank ceil(q * n) - 1, clamped to the last. The
        // returned value is the upper edge of the bucket that holds it, so the estimate
        // is never lower than the frame it names and is off by at most one bucket width.
        uint64_t target = static_cast<uint64_t>(q * static_cast<double>(count_) + 0.999999999);
        if (target > 0) {
            --target;
        }
        if (target >= count_) {
            target = count_ - 1;
        }
        uint64_t seen = 0;
        for (uint32_t i = 0; i < kFineBins; ++i) {
            seen += bins_[i];
            if (seen > target) {
                return static_cast<double>(i + 1) / kFineScale;
            }
        }
        for (uint32_t i = 0; i < kMidBins; ++i) {
            seen += bins_[kFineBins + i];
            if (seen > target) {
                return kFineLimitMs + static_cast<double>(i + 1) / kMidScale;
            }
        }
        for (uint32_t i = 0; i < kCoarseBins; ++i) {
            seen += bins_[kFineBins + kMidBins + i];
            if (seen > target) {
                return kMidLimitMs + static_cast<double>(i + 1);
            }
        }
        return overflow_max_;
    }

private:
    static constexpr double kFineLimitMs = 32.0;
    static constexpr double kFineScale = 64.0;  // buckets per ms
    static constexpr uint32_t kFineBins = 32u * 64u;
    static constexpr double kMidLimitMs = 128.0;
    static constexpr double kMidScale = 4.0;  // buckets per ms
    static constexpr uint32_t kMidBins = 96u * 4u;
    static constexpr double kCoarseLimitMs = 1024.0;
    static constexpr uint32_t kCoarseBins = 896u;
    static constexpr uint32_t kTotalBins = kFineBins + kMidBins + kCoarseBins;
    uint32_t bins_[kTotalBins + 1] = {};
    uint64_t count_ = 0;
    double overflow_max_ = 0.0;
};

// One run's frame times. Wall time is what the loop saw; GPU time is the frame's
// own timestamps, so the two together say whether a frame is waiting on the GPU or
// on the display.
struct FrameStats {
    uint32_t frames = 0;
    double wall_ms = 0.0;
    double worst_ms = 0.0;
    double gpu_ms = 0.0;
    double gpu_worst_ms = 0.0;
    uint32_t draws = 0;
    uint32_t vertices = 0;
    uint32_t triangles = 0;
    // The frustum test's own numbers for the last frame, kept the same way the draw
    // counts are: what the summary reports is that frame's picture of the world.
    uint32_t tested = 0;
    uint32_t culled = 0;
    // Surfaces drawn without ever being tested, because their mesh never got a box.
    // They are inside `draws` and outside `tested`, so the cull percentage is a
    // percentage of the tests run and not of the frame.
    uint32_t unbounded = 0;
    // The average and the worst frame say nothing about how often a frame is slow, and
    // "fly without hitches" is a question about the count, not the mean. Two fixed
    // thresholds rather than a flag: 16.7 ms is one frame at 60 Hz and 33.3 ms is two,
    // so a run says how many frames a player would have felt as a stutter.
    uint32_t over_60hz = 0;
    uint32_t over_30hz = 0;
    // The last frame's distance histogram and the window's occlusion totals, from
    // `FrameGeometry`: dist_tris is per-frame like the draw counts, occ_* accumulate
    // because the probe reports one zipped frame at a time.
    uint64_t dist_tris[6] = {};
    // Facing-bucket totals for the last frame (`FrameGeometry::facing_frame`):
    // drawn tris per bucket, the culled estimate, and emitted command count.
    uint64_t facing_tris[7] = {};
    uint64_t facing_culled = 0;
    uint64_t facing_commands = 0;
    uint64_t occ_draws = 0;
    uint64_t occ_occluded_draws = 0;
    uint64_t occ_tris = 0;
    uint64_t occ_occluded_tris = 0;
    // The probe's breakdown, accumulated like occ_*: per facing slot (eight:
    // six cardinals, other, unsplit) and per distance band (six), each a
    // {tris, occluded tris} pair.
    uint64_t occ_facing[8][2] = {};
    uint64_t occ_dist[6][2] = {};
    // CPU milliseconds spent inside the device's `flush()`, accumulated over the
    // window: the upload drain and the cull+emit record walk separately.
    double flush_upload_ms = 0.0;
    double flush_record_ms = 0.0;
    double walk_ms = 0.0;
    uint64_t walk_prof[6] = {};
    // Window totals of the integrity counters: surfaces skipped past the slab
    // limit and commands dropped past a region's capacity. Non-zero is a bug --
    // the run drew less than the world contains.
    uint64_t integrity_skipped = 0;
    uint64_t integrity_dropped = 0;
    // Hi-Z occlusion's last-frame numbers, kept like the draw counts: what the
    // pyramid tested and what the walk skipped on its answer.
    uint32_t hiz_culled = 0;
    uint32_t hiz_entries = 0;
    // Per-pass GPU times for the run: the same fixed names in the order the frame records
    // them, each over the frames it actually ran (a chain rebuilt on a settings page adds
    // its new passes without dropping the old counters).
    struct GpuPassStat {
        std::string name;
        double total_ms = 0.0;
        double worst_ms = 0.0;
        uint32_t frames = 0;
        [[nodiscard]] double average() const {
            return frames > 0 ? total_ms / static_cast<double>(frames) : 0.0;
        }
    };
    std::vector<GpuPassStat> pass_stats;

    // The tails the mean hides: a smooth mean can still hide one frame in twenty at
    // double the cost, and the budget a frame is paced to is a p95 question.
    TimeHistogram wall_histogram;
    TimeHistogram gpu_histogram;
    // Every wall sample, so the worst-1% MEAN can be reported: p99 is the boundary
    // the top 1% starts at, and how bad that slice is on average is the number a
    // hitch budget is actually written against. Bounded by the run's frame count.
    std::vector<double> wall_samples;

    void add_pass(const GpuPassTime& pass) {
        if (pass.name.empty()) {
            return;
        }
        for (GpuPassStat& stat : pass_stats) {
            if (stat.name == pass.name) {
                stat.total_ms += pass.ms;
                stat.worst_ms = std::max(stat.worst_ms, pass.ms);
                ++stat.frames;
                return;
            }
        }
        GpuPassStat stat;
        stat.name = pass.name;
        stat.total_ms = pass.ms;
        stat.worst_ms = pass.ms;
        stat.frames = 1;
        pass_stats.push_back(stat);
    }

    void add(double frame_ms, double frame_gpu_ms, uint32_t frame_draws, uint32_t frame_vertices,
             uint32_t frame_triangles, uint32_t frame_tested, uint32_t frame_culled,
             uint32_t frame_unbounded, const std::vector<GpuPassTime>& gpu_passes,
             FrameGeometry geometry = {}) {
        if (geometry.dist_tris != nullptr) {
            std::memcpy(dist_tris, geometry.dist_tris, sizeof(dist_tris));
        }
        if (geometry.occ_frame != nullptr) {
            occ_draws += geometry.occ_frame[0];
            occ_occluded_draws += geometry.occ_frame[1];
            occ_tris += geometry.occ_frame[2];
            occ_occluded_tris += geometry.occ_frame[3];
        }
        if (geometry.occ_facing != nullptr) {
            for (uint32_t f = 0; f < 8; ++f) {
                occ_facing[f][0] += geometry.occ_facing[static_cast<size_t>(f) * 2];
                occ_facing[f][1] += geometry.occ_facing[static_cast<size_t>(f) * 2 + 1];
            }
        }
        if (geometry.occ_dist != nullptr) {
            for (uint32_t d = 0; d < 6; ++d) {
                occ_dist[d][0] += geometry.occ_dist[static_cast<size_t>(d) * 2];
                occ_dist[d][1] += geometry.occ_dist[static_cast<size_t>(d) * 2 + 1];
            }
        }
        if (geometry.facing_frame != nullptr) {
            std::memcpy(facing_tris, geometry.facing_frame, sizeof(facing_tris));
            facing_culled = geometry.facing_frame[7];
            facing_commands = geometry.facing_frame[8];
        }
        flush_upload_ms += geometry.flush_upload_ms;
        flush_record_ms += geometry.flush_record_ms;
        walk_ms += geometry.walk_ms;
        if (geometry.walk_prof != nullptr) {
            for (uint32_t p = 0; p < 6; ++p) {
                walk_prof[p] += geometry.walk_prof[p];
            }
        }
        if (geometry.integrity_frame != nullptr) {
            integrity_skipped += geometry.integrity_frame[0];
            integrity_dropped += geometry.integrity_frame[1];
        }
        tested = frame_tested;
        culled = frame_culled;
        unbounded = frame_unbounded;
        hiz_culled = geometry.hiz_culled;
        hiz_entries = geometry.hiz_entries;
        ++frames;
        wall_ms += frame_ms;
        wall_histogram.add(frame_ms);
        wall_samples.push_back(frame_ms);
        worst_ms = std::max(worst_ms, frame_ms);
        if (frame_ms > 16.67) ++over_60hz;
        if (frame_ms > 33.33) ++over_30hz;
        gpu_ms += frame_gpu_ms;
        if (frame_gpu_ms > 0.0) {
            gpu_histogram.add(frame_gpu_ms);
        }
        gpu_worst_ms = std::max(gpu_worst_ms, frame_gpu_ms);
        draws = frame_draws;
        vertices = frame_vertices;
        triangles = frame_triangles;
        for (const GpuPassTime& pass : gpu_passes) {
            add_pass(pass);
        }
    }

    double average() const { return frames > 0 ? wall_ms / static_cast<double>(frames) : 0.0; }
    double gpu_average() const { return frames > 0 ? gpu_ms / static_cast<double>(frames) : 0.0; }
    double wall_p95() const { return wall_histogram.percentile(0.95); }
    double wall_p99() const { return wall_histogram.percentile(0.99); }
    double gpu_p95() const { return gpu_histogram.percentile(0.95); }
    double gpu_p99() const { return gpu_histogram.percentile(0.99); }
    // The mean of the worst ceil(frames/100) wall samples -- the average cost of
    // the slice p99 bounds. Zero on an empty window.
    double worst_1pct_avg_ms() const {
        if (wall_samples.empty()) {
            return 0.0;
        }
        std::vector<double> sorted = wall_samples;
        const size_t tail = std::max<size_t>(1, sorted.size() / 100);
        // Ascending order, nth at size - tail: every sample from nth on is one
        // of the largest `tail`, the slice the p99 boundary starts.
        const auto nth = sorted.end() - static_cast<std::ptrdiff_t>(tail);
        std::nth_element(sorted.begin(), nth, sorted.end());
        double sum = 0.0;
        for (auto it = nth; it != sorted.end(); ++it) {
            sum += *it;
        }
        return sum / static_cast<double>(tail);
    }
};

} // namespace vk1

#endif // FARLANDS_VK_SCENE_STATS_HPP
